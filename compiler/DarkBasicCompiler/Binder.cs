namespace DarkBasicCompiler;

/// <summary>A variable or array of the program.</summary>
sealed class Variable
{
    public required string Name;              // upper case, with suffix
    public required BasicType Type;
    public bool IsArray;
    public int Dimensions;                    // arrays: as declared by DIM (0: not known yet)
    public bool IsGlobal;                     // visible in every function
    public bool IsParameter;
    public FunctionDecl? Owner;               // null: the main program or global
    public string CppName = "";
}

/// <summary>Labels, GOSUB sites and temporaries of the main program or one function.</summary>
sealed class ScopeInfo
{
    public required FunctionDecl? Function;
    public Dictionary<string, Location> Labels { get; } = new();
    public List<GosubStmt> GosubSites { get; } = new();
    public Dictionary<string, Variable> Locals { get; } = new();
    public List<(string Cpp, BasicType Type)> Temporaries { get; } = new();
    public bool UsesGosub => GosubSites.Count > 0 || HasReturn;
    public bool HasReturn;
}

/// <summary>
/// Resolves names (variables, arrays, user functions, fields), gives every expression its type,
/// picks the DarkGameKit overload of each command and collects labels and DATA.
/// </summary>
sealed class Binder
{
    readonly CommandTable commands;
    readonly Diagnostics diag;
    Program program = null!;

    public Dictionary<string, TypeDecl> Types { get; } = new();
    public Dictionary<string, FunctionDecl> Functions { get; } = new();
    public Dictionary<string, Variable> Globals { get; } = new();
    public ScopeInfo MainScope { get; } = new() { Function = null };
    public Dictionary<FunctionDecl, ScopeInfo> FunctionScopes { get; } = new();
    public List<Expr> DataItems { get; } = new();
    public Dictionary<string, int> DataLabels { get; } = new();
    public HashSet<string> UsedCommands { get; } = new();
    public HashSet<string> MissingCommands { get; } = new();

    /// <summary>The value type of a command DarkGameKit does not provide, from DBPro's table.</summary>
    static BasicType RowType(Command command)
    {
        string r = command.Rows.Select(x => x.Returns).FirstOrDefault(x => x != "") ?? "L";
        return r switch
        {
            "F" => BasicType.Float, "S" => BasicType.String, "D" => BasicType.Dword, "O" => BasicType.DoubleFloat,
            "R" => BasicType.DoubleInteger, "B" => BasicType.Boolean, "Y" => BasicType.Byte, "W" => BasicType.Word,
            _ => BasicType.Integer,
        };
    }

    ScopeInfo scope = null!;
    int loopDepth;
    readonly HashSet<FunctionDecl> binding = new();
    readonly HashSet<FunctionDecl> bound = new();
    int temporaryCount;

    public Binder(CommandTable commands, Diagnostics diag)
    {
        this.commands = commands;
        this.diag = diag;
    }

    public void Bind(Program program)
    {
        this.program = program;
        foreach (var type in program.Types)
            Types.TryAdd(type.Name, type);
        foreach (var type in program.Types)
            CheckType(type);
        foreach (var f in program.Functions)
        {
            if (!Functions.TryAdd(f.Name, f))
                continue;
            FunctionScopes[f] = new ScopeInfo { Function = f };
        }

        // GLOBAL declarations and arrays are known before any code is bound
        scope = MainScope;
        DeclareGlobals(program.Main);
        foreach (var f in program.Functions)
            DeclareGlobals(f.Body, inFunction: true);

        CollectLabels(program.Main, MainScope);
        foreach (var f in program.Functions)
            CollectLabels(f.Body, FunctionScopes[f]);
        CollectData();

        scope = MainScope;
        BindBlock(program.Main);
        foreach (var f in program.Functions)
            BindFunction(f);
    }

    // ------------------------------------------------------------------------------------------
    // types
    // ------------------------------------------------------------------------------------------
    void CheckType(TypeDecl type)
    {
        foreach (var field in type.Fields)
            if (field.Type.IsUdt && !Types.ContainsKey(field.Type.UdtName!))
                diag.Error(field.At, $"type {field.Type.UdtName} is not declared");
        var path = new HashSet<string>();
        if (Recursive(type.Name, path))
            diag.Error(type.At, $"type {type.Name} contains itself");
    }

    bool Recursive(string name, HashSet<string> path)
    {
        if (!path.Add(name))
            return true;
        if (Types.TryGetValue(name, out var t))
            foreach (var f in t.Fields)
                if (f.Type.IsUdt && Recursive(f.Type.UdtName!, path))
                    return true;
        path.Remove(name);
        return false;
    }

    BasicType CheckDeclaredType(BasicType type, Location at)
    {
        if (type.IsUdt && !Types.ContainsKey(type.UdtName!))
        {
            diag.Error(at, $"type {type.UdtName} is not declared");
            return BasicType.Integer;
        }
        return type;
    }

    // ------------------------------------------------------------------------------------------
    // variables
    // ------------------------------------------------------------------------------------------
    void DeclareGlobals(List<Stmt> body, bool inFunction = false)
    {
        foreach (var s in Walk(body))
        {
            switch (s)
            {
                case DeclareStmt d when d.Scope == Scope.Global:
                {
                    var type = CheckDeclaredType(d.DeclaredType ?? BasicType.FromSuffix(d.Name), d.At);
                    if (Globals.TryGetValue(d.Name, out var existing))
                    {
                        if (existing.Type != type)
                            diag.Error(d.At, $"{d.Name} is already declared as {Describe(existing)}");
                        d.Variable = existing;
                    }
                    else
                        d.Variable = Globals[d.Name] = new Variable { Name = d.Name, Type = type, IsGlobal = true, CppName = "G_" + Mangle.Name(d.Name) };
                    break;
                }
                case DimStmt dim when dim.Scope != Scope.Local:
                {
                    // arrays are global (DBPro), also when DIM stands in a function; LOCAL DIM is not
                    var type = CheckDeclaredType(dim.DeclaredType ?? BasicType.FromSuffix(dim.Name), dim.At);
                    if (Globals.TryGetValue(ArrayKey(dim.Name), out var existing))
                    {
                        if (existing.Type != type)
                        {
                            // DBPro ignores a DIM of another type and keeps the array
                            diag.Warning(dim.At, $"array {dim.Name} is already an array of {existing.Type}; DBPro ignores this DIM");
                            dim.Ignored = true;
                        }
                        else if (existing.Dimensions != Math.Max(dim.Sizes.Count, 1))
                            existing.Dimensions = -1; // DIM with another number of dimensions
                        dim.Variable = existing;
                    }
                    else
                        dim.Variable = Globals[ArrayKey(dim.Name)] = new Variable
                        {
                            Name = dim.Name, Type = type, IsArray = true, IsGlobal = true, Dimensions = Math.Max(dim.Sizes.Count, 1),
                            CppName = "A_" + Mangle.Name(dim.Name),
                        };
                    break;
                }
            }
        }
    }

    /// <summary>Arrays have a name space of their own: a and a() are different things.</summary>
    static string ArrayKey(string name) => "&" + name;

    static string Describe(Variable v) => v.IsArray ? $"an array of {v.Type}" : $"a variable of type {v.Type}";

    Variable? LookupVariable(string name)
    {
        if (scope.Locals.TryGetValue(name, out var v))
            return v;
        if (Globals.TryGetValue(name, out v))
            return v;
        return null;
    }

    Variable? LookupArray(string name)
    {
        if (scope.Locals.TryGetValue(ArrayKey(name), out var v))
            return v;
        if (Globals.TryGetValue(ArrayKey(name), out v))
            return v;
        return null;
    }

    Variable DeclareLocal(string name, BasicType type, Location at, bool isArray = false, bool isParameter = false)
    {
        string prefix = scope.Function == null ? "M_" : "L_";
        if (isArray)
            prefix = scope.Function == null ? "MA_" : "LA_";
        var v = new Variable
        {
            Name = name, Type = type, IsArray = isArray, IsParameter = isParameter, Owner = scope.Function,
            CppName = prefix + Mangle.Name(name),
        };
        scope.Locals[isArray ? ArrayKey(name) : name] = v;
        return v;
    }

    /// <summary>A variable by name; an unknown one is declared where it is first used (its type from its suffix).</summary>
    Variable UseVariable(string name, Location at)
    {
        return LookupVariable(name) ?? DeclareLocal(name, BasicType.FromSuffix(name), at);
    }

    // ------------------------------------------------------------------------------------------
    // labels and DATA
    // ------------------------------------------------------------------------------------------
    void CollectLabels(List<Stmt> body, ScopeInfo info)
    {
        foreach (var s in Walk(body))
            if (s is LabelStmt l)
            {
                if (!info.Labels.TryAdd(l.Name, l.At))
                    diag.Error(l.At, $"label {l.Name} is declared twice");
            }
    }

    void CollectData()
    {
        void Visit(List<Stmt> body)
        {
            foreach (var s in Walk(body))
            {
                if (s is LabelStmt l)
                    DataLabels.TryAdd(l.Name, DataItems.Count);
                else if (s is DataStmt d)
                    foreach (var v in d.Values)
                    {
                        var c = Constant(v);
                        if (c == null)
                            diag.Error(v.At, "DATA takes numbers and strings only");
                        else
                            DataItems.Add(c);
                    }
            }
        }
        Visit(program.Main);
        foreach (var f in program.Functions)
            Visit(f.Body);
    }

    /// <summary>A DATA item: a literal, possibly negative.</summary>
    static Expr? Constant(Expr e) => e switch
    {
        IntLiteral or FloatLiteral or StringLiteral => e,
        UnaryExpr { Op: "-", Operand: IntLiteral i } => new IntLiteral { At = e.At, Value = -i.Value },
        UnaryExpr { Op: "-", Operand: FloatLiteral f } => new FloatLiteral { At = e.At, Value = -f.Value, Text = "-" + f.Text },
        _ => null,
    };

    /// <summary>Every statement of a block, nested ones included, in source order.</summary>
    public static IEnumerable<Stmt> Walk(IEnumerable<Stmt> body)
    {
        foreach (var s in body)
        {
            yield return s;
            IEnumerable<Stmt>? inner = s switch
            {
                IfStmt i => i.Then.Concat(i.Else ?? new List<Stmt>()),
                ForStmt f => f.Body,
                WhileStmt w => w.Body,
                RepeatStmt r => r.Body,
                DoStmt d => d.Body,
                SelectStmt sel => sel.Cases.SelectMany(c => c.Body).Concat(sel.Default ?? new List<Stmt>()),
                BlockStmt b => b.Body,
                _ => null,
            };
            if (inner != null)
                foreach (var x in Walk(inner))
                    yield return x;
        }
    }

    // ------------------------------------------------------------------------------------------
    // functions
    // ------------------------------------------------------------------------------------------
    void BindFunction(FunctionDecl f)
    {
        if (bound.Contains(f) || binding.Contains(f))
            return;
        binding.Add(f);
        var saved = (scope, loopDepth);
        scope = FunctionScopes[f];
        loopDepth = 0;
        foreach (var p in f.Params)
        {
            var type = CheckDeclaredType(p.Type, p.At);
            if (scope.Locals.ContainsKey(p.Name))
                diag.Error(p.At, $"parameter {p.Name} appears twice");
            p.Variable = DeclareLocal(p.Name, type, p.At, p.IsArray, isParameter: true);
            if (p.IsArray)
                p.Variable.Dimensions = -1;
        }
        BindBlock(f.Body);
        if (f.ReturnValue != null)
        {
            BindExpr(f.ReturnValue);
            f.ReturnType = f.ReturnValue.Type;
        }
        foreach (var s in Walk(f.Body))
            if (s is ExitFunctionStmt { Value: { } v } && f.ReturnType != null && !Assignable(f.ReturnType, v.Type))
                diag.Error(v.At, $"EXITFUNCTION returns {v.Type}, ENDFUNCTION {f.ReturnType}");
        (scope, loopDepth) = saved;
        binding.Remove(f);
        bound.Add(f);
    }

    /// <summary>The type a function returns, binding it first when needed.</summary>
    BasicType? ReturnTypeOf(FunctionDecl f, Location at)
    {
        if (!bound.Contains(f) && !binding.Contains(f))
            BindFunction(f);
        if (binding.Contains(f) && f.ReturnType == null && f.ReturnValue != null)
        {
            // recursion before the ENDFUNCTION value is known: a literal or a name tells it
            return f.ReturnValue switch
            {
                StringLiteral => BasicType.String,
                FloatLiteral => BasicType.Float,
                NameExpr n when FunctionScopes[f].Locals.TryGetValue(n.Name, out var v) => v.Type,
                NameExpr n => BasicType.FromSuffix(n.Name),
                _ => BasicType.Integer,
            };
        }
        return f.ReturnType;
    }

    // ------------------------------------------------------------------------------------------
    // statements
    // ------------------------------------------------------------------------------------------
    void BindBlock(List<Stmt> body)
    {
        foreach (var s in body)
        {
            try
            {
                BindStmt(s);
            }
            catch (CompileError e)
            {
                diag.Error(e.Location, e.Message);
            }
        }
    }

    void BindStmt(Stmt s)
    {
        switch (s)
        {
            case AssignStmt a:
                BindTarget(a.Target);
                BindExpr(a.Value);
                RequireAssignable(a.Target.Type, a.Value, "assign");
                break;
            case CommandStmt c:
                BindArgs(c.Args);
                c.Function = ResolveCommand(c.Command, c.Args, c.At, wantValue: false);
                break;
            case CallStmt call:
                BindCall(call.Call, statement: true);
                break;
            case IfStmt i:
                BindCondition(i.Condition);
                BindBlock(i.Then);
                if (i.Else != null)
                    BindBlock(i.Else);
                break;
            case ForStmt f:
                BindTarget(f.Variable);
                if (!f.Variable.Type.IsNumeric)
                    diag.Error(f.Variable.At, "the FOR variable must be a number");
                BindExpr(f.From);
                BindExpr(f.To);
                if (f.Step != null)
                    BindExpr(f.Step);
                RequireNumeric(f.From);
                RequireNumeric(f.To);
                if (f.Step != null)
                    RequireNumeric(f.Step);
                Loop(f.Body);
                break;
            case WhileStmt w:
                BindCondition(w.Condition);
                Loop(w.Body);
                break;
            case RepeatStmt r:
                Loop(r.Body);
                BindCondition(r.Condition);
                break;
            case DoStmt d:
                Loop(d.Body);
                break;
            case ExitStmt e:
                if (loopDepth == 0)
                    diag.Warning(e.At, "EXIT outside a loop does nothing");
                break;
            case SelectStmt sel:
                BindExpr(sel.Value);
                if (sel.Value.Type.IsUdt)
                    diag.Error(sel.Value.At, "SELECT needs a number or a string");
                foreach (var c in sel.Cases)
                {
                    foreach (var v in c.Values)
                    {
                        BindExpr(v);
                        if (v.Type.IsString != sel.Value.Type.IsString)
                            diag.Error(v.At, $"CASE value of type {v.Type} for a SELECT of type {sel.Value.Type}");
                    }
                    BindBlock(c.Body);
                }
                if (sel.Default != null)
                    BindBlock(sel.Default);
                break;
            case LabelStmt:
                break;
            case GotoStmt g:
                if (!scope.Labels.ContainsKey(g.Label))
                    diag.Error(g.At, $"label {g.Label} not found{(scope.Function != null ? " in function " + scope.Function.Name : "")}");
                break;
            case GosubStmt g:
                if (!scope.Labels.ContainsKey(g.Label))
                    diag.Error(g.At, $"label {g.Label} not found{(scope.Function != null ? " in function " + scope.Function.Name : "")}");
                scope.GosubSites.Add(g);
                break;
            case ReturnStmt r:
                if (scope.Function != null)
                    diag.Error(r.At, "RETURN inside a function (use EXITFUNCTION)");
                scope.HasReturn = true;
                break;
            case FunctionBarrierStmt:
                break;
            case EndStmt:
                break;
            case ExitFunctionStmt ef:
                if (scope.Function == null)
                    diag.Error(ef.At, "EXITFUNCTION outside a function");
                if (ef.Value != null)
                    BindExpr(ef.Value);
                break;
            case DimStmt dim:
                BindDim(dim);
                break;
            case UndimStmt u:
                u.Variable = LookupArray(u.Name);
                if (u.Variable == null)
                    diag.Error(u.At, $"array {u.Name} is not declared");
                break;
            case DeclareStmt d:
                BindDeclare(d);
                break;
            case DataStmt:
                break;
            case ReadStmt r:
                foreach (var target in r.Targets)
                {
                    BindTarget(target);
                    if (target.Type.IsUdt)
                        diag.Error(target.At, "READ cannot read a whole type");
                }
                break;
            case RestoreStmt rs:
                if (rs.Label != null && !DataLabels.ContainsKey(rs.Label))
                    diag.Error(rs.At, $"label {rs.Label} not found");
                break;
            case IncStmt inc:
                BindTarget(inc.Target);
                if (!inc.Target.Type.IsNumeric)
                    diag.Error(inc.Target.At, $"{(inc.Decrement ? "DEC" : "INC")} needs a number");
                if (inc.Amount != null)
                {
                    BindExpr(inc.Amount);
                    RequireNumeric(inc.Amount);
                }
                break;
            case PrintStmt pr:
                foreach (var item in pr.Items)
                {
                    BindExpr(item);
                    if (item.Type.IsUdt)
                        diag.Error(item.At, "PRINT cannot print a whole type");
                }
                break;
            case InputStmt input:
                if (input.Prompt != null)
                    BindExpr(input.Prompt);
                BindTarget(input.Target);
                if (input.Target.Type.IsUdt)
                    diag.Error(input.Target.At, "INPUT needs a number or string variable");
                break;
            case ArrayCommandStmt ac:
                BindArrayRef(ac.Array, ac.Command);
                if (ac.Argument != null)
                {
                    BindExpr(ac.Argument);
                    RequireNumeric(ac.Argument);
                }
                break;
            case BlockStmt b:
                BindBlock(b.Body);
                break;
            case NopStmt:
                break;
            default:
                throw new CompileError(s.At, $"statement {s.GetType().Name} is not supported");
        }
    }

    void Loop(List<Stmt> body)
    {
        loopDepth++;
        BindBlock(body);
        loopDepth--;
    }

    void BindDim(DimStmt dim)
    {
        foreach (var size in dim.Sizes)
        {
            BindExpr(size);
            RequireNumeric(size);
        }
        if (dim.Sizes.Count > 9)
            diag.Error(dim.At, "DIM takes at most 9 dimensions");
        if (dim.Variable != null)
            return; // a global array, declared before binding
        // LOCAL DIM in a function
        var type = CheckDeclaredType(dim.DeclaredType ?? BasicType.FromSuffix(dim.Name), dim.At);
        if (scope.Locals.TryGetValue(ArrayKey(dim.Name), out var existing))
        {
            if (existing.Type != type)
            {
                diag.Warning(dim.At, $"array {dim.Name} is already an array of {existing.Type}; DBPro ignores this DIM");
                dim.Ignored = true;
            }
            dim.Variable = existing;
            return;
        }
        dim.Variable = DeclareLocal(dim.Name, type, dim.At, isArray: true);
        dim.Variable.Dimensions = Math.Max(dim.Sizes.Count, 1);
    }

    void BindDeclare(DeclareStmt d)
    {
        if (d.Variable == null)
        {
            var type = CheckDeclaredType(d.DeclaredType ?? BasicType.FromSuffix(d.Name), d.At);
            if (scope.Locals.TryGetValue(d.Name, out var existing))
            {
                if (existing.Type != type)
                    diag.Error(d.At, $"{d.Name} is already declared as {Describe(existing)}");
                d.Variable = existing;
            }
            else if (d.Scope != Scope.Local && Globals.TryGetValue(d.Name, out var global))
            {
                if (global.Type != type)
                    diag.Error(d.At, $"{d.Name} is already declared GLOBAL as {global.Type}");
                d.Variable = global;
            }
            else
                d.Variable = DeclareLocal(d.Name, type, d.At);
        }
        if (d.Initial != null)
        {
            BindExpr(d.Initial);
            RequireAssignable(d.Variable.Type, d.Initial, "assign");
        }
    }

    // ------------------------------------------------------------------------------------------
    // expressions
    // ------------------------------------------------------------------------------------------
    void BindArgs(List<Expr> args)
    {
        foreach (var a in args)
            BindExpr(a);
    }

    void BindCondition(Expr e)
    {
        BindExpr(e);
        if (!e.Type.IsNumeric)
            diag.Error(e.At, $"a condition must be a number, not {e.Type}");
    }

    void RequireNumeric(Expr e)
    {
        if (!e.Type.IsNumeric)
            diag.Error(e.At, $"number expected, not {e.Type}");
    }

    static bool Assignable(BasicType to, BasicType from) =>
        to.IsNumeric ? from.IsNumeric : to == from;

    void RequireAssignable(BasicType to, Expr value, string what)
    {
        if (!Assignable(to, value.Type))
            diag.Error(value.At, $"cannot {what} {value.Type} to {to}");
    }

    /// <summary>Binds an expression that can be assigned to.</summary>
    void BindTarget(Expr e)
    {
        switch (e)
        {
            case NameExpr n:
                n.Variable = UseVariable(n.Name, n.At);
                n.Type = n.Variable.Type;
                break;
            case CallExpr c:
                var array = LookupArray(c.Name);
                if (array == null)
                {
                    diag.Error(c.At, Functions.ContainsKey(c.Name)
                        ? $"cannot assign to function {c.Name}"
                        : $"array {c.Name} is not declared (DIM {c.Name}(...))");
                    c.Type = BasicType.FromSuffix(c.Name);
                    return;
                }
                BindArrayElement(c, array);
                break;
            case FieldExpr f:
                BindExpr(f);
                break;
            case DerefExpr d:
                BindExpr(d);
                break;
            default:
                diag.Error(e.At, "a variable, array element or field is needed here");
                break;
        }
    }

    void BindArrayElement(CallExpr c, Variable array)
    {
        c.Array = array;
        c.Type = array.Type;
        BindArgs(c.Args);
        foreach (var a in c.Args)
            if (!a.Type.IsIntegral)
                diag.Error(a.At, $"an array subscript must be an integer, not {a.Type} (use INT())");
        if (c.Args.Count > 0 && array.Dimensions > 0 && c.Args.Count != array.Dimensions)
            diag.Error(c.At, $"array {c.Name} has {array.Dimensions} dimension(s), not {c.Args.Count}");
    }

    /// <summary>The array of a list command: name() or name.</summary>
    void BindArrayRef(Expr e, string command)
    {
        string? name = e switch { CallExpr { Args.Count: 0 } c => c.Name, NameExpr n => n.Name, _ => null };
        var array = name != null ? LookupArray(name) : null;
        if (array == null)
        {
            diag.Error(e.At, $"{command} needs an array: name()");
            return;
        }
        if (e is CallExpr call)
        {
            call.Array = array;
            call.Type = array.Type;
        }
        else if (e is NameExpr n)
        {
            n.Variable = array;
            n.Type = array.Type;
        }
    }

    void BindCall(CallExpr c, bool statement)
    {
        if (Functions.TryGetValue(c.Name, out var f))
        {
            c.Function = f;
            BindArgs(c.Args);
            if (c.Args.Count != f.Params.Count)
                diag.Error(c.At, $"function {f.Name} takes {f.Params.Count} parameter(s), not {c.Args.Count}");
            else
                for (int i = 0; i < c.Args.Count; i++)
                {
                    var param = f.Params[i];
                    if (param.IsArray)
                        BindArrayRef(c.Args[i], $"parameter {param.Name} of {f.Name}");
                    else
                        RequireAssignable(param.Type, c.Args[i], "pass");
                }
            var ret = ReturnTypeOf(f, c.At);
            if (!statement && ret == null)
                diag.Error(c.At, $"function {f.Name} returns no value");
            c.Type = ret ?? BasicType.Integer;
            return;
        }
        if (statement)
            throw new CompileError(c.At, c.EmptyBrackets && c.Args.Count == 0
                ? $"unknown command or function {c.Name}"
                : $"unknown command, function or array {c.Name}");
        var array = LookupArray(c.Name);
        if (array == null)
            throw new CompileError(c.At, $"unknown function or array {c.Name}");
        BindArrayElement(c, array);
    }

    public void BindExpr(Expr e)
    {
        switch (e)
        {
            case IntLiteral i:
                // hex, binary and octal literals are dwords; decimals that do not fit 32 bits double integers
                i.Type = i.Radix != 10 ? BasicType.Dword
                    : i.Value is >= int.MinValue and <= int.MaxValue ? BasicType.Integer : BasicType.DoubleInteger;
                break;
            case FloatLiteral f:
                f.Type = IsDoubleLiteral(f.Text) ? BasicType.DoubleFloat : BasicType.Float;
                break;
            case StringLiteral s:
                s.Type = BasicType.String;
                break;
            case NameExpr n:
            {
                var v = LookupVariable(n.Name);
                if (v == null && Functions.TryGetValue(n.Name, out var fn) && fn.Params.Count == 0)
                    throw new CompileError(n.At, $"write {n.Name}() to call the function");
                BindTarget(n);
                break;
            }
            case CallExpr c:
                BindCall(c, statement: false);
                break;
            case CommandExpr ce:
                BindArgs(ce.Args);
                ce.Function = ResolveCommand(ce.Command, ce.Args, ce.At, wantValue: true);
                ce.Type = ce.Function?.Returns ?? RowType(ce.Command);
                break;
            case FieldExpr fe:
            {
                // DBPro (DoValueComplexVariable): in a function, name.field without a local or GLOBAL
                // variable of that name is the main program's variable, although it is not GLOBAL
                if (fe.Target is NameExpr owner && scope.Function != null && LookupVariable(owner.Name) == null
                    && MainScope.Locals.TryGetValue(owner.Name, out var mainVariable) && mainVariable.Type.IsUdt)
                {
                    owner.Variable = mainVariable;
                    owner.Type = mainVariable.Type;
                }
                else
                    BindExpr(fe.Target);
                if (!fe.Target.Type.IsUdt || !Types.TryGetValue(fe.Target.Type.UdtName!, out var type))
                    throw new CompileError(fe.At, $"{fe.Field}: fields need a variable of a user type, not {fe.Target.Type}");
                var field = type.Fields.FirstOrDefault(x => x.Name == fe.Field)
                    ?? throw new CompileError(fe.At, $"type {type.Name} has no field {fe.Field}");
                fe.Type = field.Type;
                break;
            }
            case UnaryExpr u:
                BindExpr(u.Operand);
                if (u.Op == "-")
                {
                    RequireNumeric(u.Operand);
                    u.Type = u.Operand.Type.Kind is TypeKind.Byte or TypeKind.Word or TypeKind.Boolean ? BasicType.Integer : u.Operand.Type;
                }
                else
                {
                    RequireNumeric(u.Operand);
                    u.Type = u.Op == ".." && u.Operand.Type.IsIntegral ? Promote(u.Operand.Type, BasicType.Integer) : BasicType.Integer;
                }
                break;
            case BinaryExpr b:
                BindBinary(b);
                break;
            case DerefExpr d:
                BindTarget(d.Address);
                if (!d.Address.Type.IsNumeric)
                    diag.Error(d.At, "* needs a variable holding an address");
                d.Type = d.Address.Type.IsNumeric ? d.Address.Type : BasicType.Integer;
                break;
            case ArrayFunctionExpr af:
                BindArrayRef(af.Array, af.Function);
                af.Type = BasicType.Integer;
                break;
            default:
                throw new CompileError(e.At, $"expression {e.GetType().Name} is not supported");
        }
    }

    /// <summary>DBPro makes a float literal a double float when it has an exponent or a nonzero
    /// digit from the sixth decimal place on.</summary>
    static bool IsDoubleLiteral(string text)
    {
        if (text.Contains('e') || text.Contains('E'))
            return true;
        int dot = text.IndexOf('.');
        if (dot < 0)
            return false;
        string decimals = text[(dot + 1)..];
        return decimals.Length > 5 && decimals[5..].Any(c => c is >= '1' and <= '9');
    }

    void BindBinary(BinaryExpr b)
    {
        BindExpr(b.Left);
        BindExpr(b.Right);
        var l = b.Left.Type;
        var r = b.Right.Type;
        switch (b.Op)
        {
            case "=": case "<>": case "<": case ">": case "<=": case ">=":
                if (l.IsString != r.IsString || l.IsUdt || r.IsUdt)
                    diag.Error(b.At, $"cannot compare {l} with {r}");
                b.Type = BasicType.Integer;
                return;
            case "AND": case "OR": case "XOR":
                if (!l.IsNumeric || !r.IsNumeric)
                    diag.Error(b.At, $"{b.Op} needs numbers");
                b.Type = BasicType.Integer;
                return;
            case "+":
                if (l.IsString || r.IsString)
                {
                    if (!(l.IsString && r.IsString))
                        diag.Error(b.At, $"cannot add {l} and {r} (use STR$ to turn a number into a string)");
                    b.Type = BasicType.String;
                    return;
                }
                break;
            case "&&": case "||": case "~~": case "..": case "<<": case ">>":
                if (!l.IsNumeric || !r.IsNumeric)
                    diag.Error(b.At, $"{b.Op} needs numbers");
                b.Type = Promote(l.IsFloating ? BasicType.Integer : l, r.IsFloating ? BasicType.Integer : r);
                return;
        }
        if (!l.IsNumeric || !r.IsNumeric)
        {
            diag.Error(b.At, $"{b.Op} needs numbers, not {l} and {r}");
            b.Type = BasicType.Integer;
            return;
        }
        b.Type = Promote(l, r);
    }

    /// <summary>
    /// The type of arithmetic on two numbers, as DBPro's MathOp decides it: equal types keep
    /// their type; double float, then float, then double integer on either side win; otherwise
    /// the left operand decides (integer stays integer, byte/word/boolean/dword become dword).
    /// </summary>
    public static BasicType Promote(BasicType left, BasicType right)
    {
        if (left == right)
            return left;
        if (left.Kind == TypeKind.DoubleFloat || right.Kind == TypeKind.DoubleFloat)
            return BasicType.DoubleFloat;
        if (left.Kind == TypeKind.Float || right.Kind == TypeKind.Float)
            return BasicType.Float;
        if (left.Kind == TypeKind.DoubleInteger || right.Kind == TypeKind.DoubleInteger)
            return BasicType.DoubleInteger;
        return left.Kind == TypeKind.Integer ? BasicType.Integer : BasicType.Dword;
    }

    // ------------------------------------------------------------------------------------------
    // commands
    // ------------------------------------------------------------------------------------------
    CppFunction? ResolveCommand(Command command, List<Expr> args, Location at, bool wantValue)
    {
        if (!command.Provided)
        {
            // the program still builds; the command reports itself once when it runs
            if (MissingCommands.Add(command.Name))
                diag.Warning(at, $"{command.Name} is not provided by DarkGameKit: it does nothing");
            return null;
        }
        UsedCommands.Add(command.Name);
        CppFunction? best = null;
        int bestScore = int.MaxValue;
        foreach (var f in command.Functions)
        {
            if (args.Count < f.MinArgs || args.Count > f.MaxArgs)
                continue;
            if (wantValue && f.Returns == null)
                continue;
            int score = 0;
            for (int i = 0; i < args.Count && score < int.MaxValue; i++)
            {
                int s = ArgumentScore(f.Params[i], args[i]);
                score = s == int.MaxValue ? int.MaxValue : score + s;
            }
            if (score <= bestScore) // on a tie the later overload wins, as in DBPro
            {
                best = f;
                bestScore = score;
            }
        }
        if (best == null)
        {
            var forms = command.Rows.Where(r => !wantValue || r.Returns != "")
                .Select(r => r.Params == "" ? "no parameters" : r.Params).Distinct().ToList();
            string expected = forms.Count > 0 ? " (DBPro: " + string.Join(" | ", forms) + ")" : "";
            if (wantValue && !command.Functions.Any(f => f.Returns != null))
                diag.Error(at, $"{command.Name} returns no value");
            else
                diag.Error(at, $"{command.Name} does not take {args.Count} parameter(s) of these types{expected}");
        }
        return best;
    }

    static int ArgumentScore(CppParam param, Expr arg)
    {
        var t = arg.Type;
        if (param.IsOutput)
        {
            // a variable the command fills; a number of another type goes through a temporary
            bool lvalue = arg is NameExpr or FieldExpr or CallExpr { Array: not null } or DerefExpr;
            if (!lvalue)
                return int.MaxValue;
            if (t == param.Type)
                return 0;
            return t.IsNumeric && param.Type.IsNumeric ? 1 : int.MaxValue;
        }
        if (param.Type.IsString)
            return t.IsString ? 0 : int.MaxValue;
        if (!t.IsNumeric)
            return int.MaxValue;
        if (t.Kind == param.Type.Kind)
            return 0;
        if (t.IsIntegral && param.Type.IsIntegral)
            return 1;
        if (t.IsIntegral && param.Type.IsFloating)
            return 2;
        if (t.IsFloating && param.Type.IsFloating)
            return 1;
        return 3; // float to integer
    }

    public string NewTemporary(BasicType type)
    {
        string name = "t" + ++temporaryCount;
        scope.Temporaries.Add((name, type));
        return name;
    }
}
