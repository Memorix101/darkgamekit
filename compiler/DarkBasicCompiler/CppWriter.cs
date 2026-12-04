using System.Globalization;
using System.Text;

namespace DarkBasicCompiler;

/// <summary>
/// Writes the bound program as C++ for DarkGameKit. Every expression is written as a value of
/// its BASIC type's C++ type, with DBPro's operator grouping made explicit by brackets.
/// The main program is one function; GOTO and GOSUB become C++ labels and gotos (all
/// variables are declared at the top of their function, so no jump skips an initialisation).
/// </summary>
sealed class CppWriter
{
    readonly Program program;
    readonly Binder b;
    readonly DbproProject project;
    readonly bool debugger;
    readonly StringBuilder output = new();

    // --debugger: the program's files, numbered for dbrt::dbg::Stmt
    readonly Dictionary<string, int> fileNumbers = new(StringComparer.OrdinalIgnoreCase);
    readonly List<string> files = new();

    // the function being written
    StringBuilder body = new();
    int indent;
    ScopeInfo scope = null!;
    readonly List<string> temporaries = new();
    int gosubSites;
    int temporaryCount;
    string gosubStack = "";
    FunctionDecl? function;

    static readonly HashSet<string> CppKeywords = new()
    {
        "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break", "case", "catch",
        "char", "class", "compl", "const", "constexpr", "const_cast", "continue", "decltype", "default", "delete",
        "do", "double", "dynamic_cast", "else", "enum", "explicit", "export", "extern", "false", "float", "for",
        "friend", "goto", "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "not",
        "not_eq", "nullptr", "operator", "or", "or_eq", "private", "protected", "public", "register",
        "reinterpret_cast", "return", "short", "signed", "sizeof", "static", "static_assert", "static_cast",
        "struct", "switch", "template", "this", "thread_local", "throw", "true", "try", "typedef", "typeid",
        "typename", "union", "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq",
    };

    /// <param name="debugger">write the hooks of the IDE's debugger (dgkc --debugger)</param>
    public CppWriter(Program program, Binder binder, DbproProject project, bool debugger = false)
    {
        this.program = program;
        b = binder;
        this.project = project;
        this.debugger = debugger;
    }

    int FileNumber(string file)
    {
        file = Path.GetFullPath(file);
        if (!fileNumbers.TryGetValue(file, out int n))
        {
            n = files.Count;
            fileNumbers[file] = n;
            files.Add(file);
        }
        return n;
    }

    /// <summary>A C++ string literal of a file path, in UTF-8.</summary>
    static string QuoteUtf8(string text) =>
        Quote(new string(Encoding.UTF8.GetBytes(text).Select(x => (char)x).ToArray()));

    /// <summary>The debugger's description of variables: dbrt::dbg::Item::Of("name", cppName).</summary>
    static string Items(IEnumerable<Variable> variables) =>
        string.Join(", ", variables.Select(v => $"dbrt::dbg::Item::Of({Quote(v.Name.ToLowerInvariant())}, {v.CppName})"));

    public string Write()
    {
        var o = output;
        o.AppendLine($"// {Path.GetFileName(project.MainFile)} - translated from DarkBASIC Professional by dgkc");
        o.AppendLine("// (generated: edit the BASIC program, not this file)");
        if (debugger)
            o.AppendLine("#define DGK_DEBUGGER");
        o.AppendLine("#include \"DBProRuntime.h\"");
        o.AppendLine();
        o.AppendLine("using namespace std::string_literals;");
        o.AppendLine();
        WriteTypes();
        WriteVariables();
        WriteData();

        if (program.Functions.Count > 0)
        {
            o.AppendLine("// functions");
            foreach (var f in program.Functions)
                o.AppendLine($"static {Signature(f)};");
            o.AppendLine();
        }

        scope = b.MainScope;
        function = null;
        WriteFunctionBody("static void dgk_main()", program.Main, null);
        foreach (var f in program.Functions)
        {
            scope = b.FunctionScopes[f];
            function = f;
            WriteFunctionBody("static " + Signature(f), f.Body, f);
        }

        o.AppendLine("void DarkGDK(void)");
        o.AppendLine("{");
        if (project.Title != null)
            o.AppendLine($"\tdbSetWindowTitle({Quote(project.Title)});");
        var (width, height, depth) = project.StartResolution;
        if (width > 0 && height > 0 && (width, height) != (640, 480))
            o.AppendLine($"\tdbSetDisplayMode({width}, {height}, {(depth > 0 ? depth : 32)});");
        // graphics mode= as DBPro's display types: 0 hidden, 1 window, 2 desktop, 3 fullscreen, 4 fulldesktop;
        // under the debugger the full screen modes become desktop, as in DBPro
        int mode = project.GraphicsMode switch
        {
            "hidden" => 0,
            "desktop" => 2,
            "fullscreen" => 3,
            "fulldesktop" => 4,
            _ => 1,
        };
        if (debugger && mode >= 3)
            mode = 2;
        if (mode != 1)
            o.AppendLine($"\tdbrt::InitialDisplay({mode});");
        if (b.DataItems.Count > 0)
            o.AppendLine("\tdbrt::Data().items = dgk_data;\n\tdbrt::Data().count = (int)(sizeof(dgk_data) / sizeof(dgk_data[0]));");
        o.AppendLine("\tdgk_main();");
        o.AppendLine("}");
        o.AppendLine();
        o.AppendLine("int main(int argc, char* argv[])");
        o.AppendLine("{");
        o.AppendLine("\t(void)argc;");
        o.AppendLine("\t(void)argv;");
        if (debugger)
        {
            FileNumber(project.MainFile);
            o.AppendLine("\tstatic const char* const files[] = { " + string.Join(", ", files.Select(QuoteUtf8)) + " };");
            o.AppendLine($"\tdbrt::dbg::Start(files, {files.Count}, {{ {Items(b.Globals.Values)} }}, {{ {Items(b.MainScope.Locals.Values)} }});");
        }
        o.AppendLine("\tStartGDK();");
        o.AppendLine("\tDarkGDK();");
        o.AppendLine("\treturn 0;");
        o.AppendLine("}");
        return o.ToString().Replace("\r\n", "\n");
    }

    // ------------------------------------------------------------------------------------------
    // declarations
    // ------------------------------------------------------------------------------------------
    static string Field(string name)
    {
        string n = Mangle.Name(name);
        return CppKeywords.Contains(n) ? n + "_" : n;
    }

    void WriteTypes()
    {
        if (program.Types.Count == 0)
            return;
        output.AppendLine("// user-defined types");
        var written = new HashSet<string>();
        void Write(TypeDecl t)
        {
            if (!written.Add(t.Name))
                return;
            foreach (var f in t.Fields)
                if (f.Type.IsUdt && b.Types.TryGetValue(f.Type.UdtName!, out var inner))
                    Write(inner);
            output.AppendLine($"struct T_{Mangle.Name(t.Name)}");
            output.AppendLine("{");
            foreach (var f in t.Fields)
                output.AppendLine($"\t{CppType(f.Type)} {Field(f.Name)}{Initializer(f.Type)};");
            output.AppendLine("};");
            output.AppendLine();
            if (debugger)
            {
                // how the debugger shows the type: its name and fields
                string cpp = $"T_{Mangle.Name(t.Name)}";
                output.AppendLine($"template <> struct dbrt::dbg::Udt<{cpp}>");
                output.AppendLine("{");
                output.AppendLine($"\tstatic constexpr const char* name = {Quote(t.Name.ToLowerInvariant())};");
                output.AppendLine($"\tstatic void Fields(const {cpp}& v, std::vector<dbrt::dbg::Item>& out)");
                output.AppendLine("\t{");
                foreach (var f in t.Fields)
                    output.AppendLine($"\t\tout.push_back(dbrt::dbg::Item::Of({Quote(f.Name.ToLowerInvariant())}, v.{Field(f.Name)}));");
                output.AppendLine("\t}");
                output.AppendLine("};");
                output.AppendLine();
            }
        }
        foreach (var t in b.Types.Values)
            Write(t);
    }

    static string CppType(BasicType t) => t.IsUdt ? "T_" + Mangle.Name(t.UdtName!) : t.Cpp;

    static string Initializer(BasicType t) => t.IsString ? "" : t.IsUdt ? "{}" : " = 0";

    static string Declaration(Variable v)
    {
        if (v.IsArray)
            return $"dbrt::Array<{CppType(v.Type)}> {v.CppName}";
        return $"{CppType(v.Type)} {v.CppName}{Initializer(v.Type)}";
    }

    void WriteVariables()
    {
        if (b.Globals.Count > 0)
        {
            output.AppendLine("// globals (GLOBAL variables and arrays)");
            foreach (var v in b.Globals.Values)
                output.AppendLine($"static {Declaration(v)};");
            output.AppendLine();
        }
        var mainLocals = b.MainScope.Locals.Values.ToList();
        if (mainLocals.Count > 0)
        {
            output.AppendLine("// variables of the main program");
            foreach (var v in mainLocals)
                output.AppendLine($"static {Declaration(v)};");
            output.AppendLine();
        }
    }

    void WriteData()
    {
        if (b.DataItems.Count == 0)
            return;
        output.AppendLine("// DATA");
        output.AppendLine("static const dbrt::DataItem dgk_data[] =");
        output.AppendLine("{");
        foreach (var item in b.DataItems)
            output.AppendLine(item switch
            {
                StringLiteral s => $"\t{{ 2, 0, {Quote(s.Value)} }},",
                IntLiteral i => $"\t{{ 1, {i.Value}.0, nullptr }},",
                FloatLiteral f => $"\t{{ 1, {f.Value.ToString("R", CultureInfo.InvariantCulture)}, nullptr }},",
                _ => "\t{ 1, 0, nullptr },",
            });
        output.AppendLine("};");
        output.AppendLine();
    }

    string Signature(FunctionDecl f)
    {
        string ret = f.ReturnType == null ? "void" : CppType(f.ReturnType);
        string ps = string.Join(", ", f.Params.Select(p => $"{CppType(p.Variable!.Type)} {p.Variable.CppName}"));
        return $"{ret} {f.CppName}({ps})";
    }

    void WriteFunctionBody(string signature, List<Stmt> statements, FunctionDecl? f)
    {
        body = new StringBuilder();
        temporaries.Clear();
        gosubSites = 0;
        indent = 1;
        gosubStack = f == null ? "dgk_gosub" : "gosub";
        WriteBlock(statements);
        if (f != null && f.ReturnType != null)
            Line($"return {Convert(f.ReturnValue!, f.ReturnType)};");
        else if (f == null)
            Line("dbrt::End(); // the end of the main program");

        output.AppendLine(signature);
        output.AppendLine("{");
        if (f != null)
            foreach (var v in b.FunctionScopes[f].Locals.Values.Where(v => !v.IsParameter))
                output.AppendLine($"\t{Declaration(v)};");
        if (f != null && debugger)
            output.AppendLine($"\tdbrt::dbg::Scope dgk_frame({Quote(f.Name.ToLowerInvariant())}, {{ {Items(b.FunctionScopes[f].Locals.Values)} }});");
        if (scope.UsesGosub)
            output.AppendLine(f == null ? "\tstatic std::vector<int> dgk_gosub;" : "\tstd::vector<int> gosub;");
        foreach (var t in temporaries)
            output.AppendLine("\t" + t + ";");
        output.Append(body);
        output.AppendLine("}");
        output.AppendLine();
    }

    string Temporary(BasicType type)
    {
        string name = "t" + ++temporaryCount;
        temporaries.Add($"{CppType(type)} {name}{Initializer(type)}");
        return name;
    }

    // ------------------------------------------------------------------------------------------
    // statements
    // ------------------------------------------------------------------------------------------
    void Line(string text) => body.Append('\t', indent).AppendLine(text);

    /// <summary>The line dbrt::line holds at this point of the C++, or -1 if that is not known.</summary>
    int lineKnown = -1;

    /// <summary>
    /// Writes statements, each preceded by the update of dbrt::line (for runtime error messages)
    /// when its line differs from the previous one. Where control can arrive from elsewhere
    /// (block starts, labels, after loops and branches) the line is written again.
    /// </summary>
    void WriteBlock(List<Stmt> statements)
    {
        lineKnown = -1;
        foreach (var s in statements)
        {
            bool runs = s is not (LabelStmt or DataStmt or NopStmt or FunctionBarrierStmt or BlockStmt)
                        && !(s is EndStmt { Implicit: true });
            if (runs && s.At.Line > 0 && s.At.Line != lineKnown)
            {
                Line(debugger ? $"dbrt::dbg::Stmt({FileNumber(s.At.File)}, {s.At.Line});" : $"dbrt::line = {s.At.Line};");
                lineKnown = s.At.Line;
            }
            WriteStmt(s);
            if (s is IfStmt or ForStmt or WhileStmt or RepeatStmt or DoStmt or SelectStmt or LabelStmt
                or GosubStmt or BlockStmt)
                lineKnown = -1;
        }
    }

    void Open(string head)
    {
        if (head != "")
            Line(head);
        Line("{");
        indent++;
    }

    void Close(string tail = "}")
    {
        indent--;
        Line(tail);
    }

    bool lastWasBarrier;

    void WriteStmt(Stmt s)
    {
        if (s is not (FunctionBarrierStmt or LabelStmt or DataStmt))
            lastWasBarrier = false;
        switch (s)
        {
            case AssignStmt a:
                Line($"{Target(a.Target)} = {Convert(a.Value, a.Target.Type)};");
                break;
            case CommandStmt c:
                if (c.Function == null)
                {
                    Line($"dbrt::Missing({Quote(c.Command.Name)});");
                    break;
                }
                Line(Call(c.Command, c.Function, c.Args) + ";");
                if (c.Command.Name == "SYNC ON")
                    Line("dbrt::SyncOn() = true;");
                else if (c.Command.Name == "SYNC OFF")
                    Line("dbrt::SyncOn() = false;");
                break;
            case CallStmt call:
                Line(Expression(call.Call, false) + ";");
                break;
            case IfStmt i:
                Open($"if ({Condition(i.Condition)})");
                WriteBlock(i.Then);
                if (i.Else != null)
                {
                    Close();
                    Open("else");
                    WriteBlock(i.Else);
                }
                Close();
                break;
            case ForStmt f:
                WriteFor(f);
                break;
            case WhileStmt w:
                Open($"while ({Condition(w.Condition)})");
                WriteBlock(w.Body);
                Line("dbrt::Tick();");
                Close();
                break;
            case RepeatStmt r:
                Open("do");
                WriteBlock(r.Body);
                Line("dbrt::Tick();");
                Close($"}} while (!({Condition(r.Condition)}));");
                break;
            case DoStmt d:
                Open("for (;;)");
                WriteBlock(d.Body);
                Line("dbrt::Tick();");
                Close();
                break;
            case ExitStmt:
                Line("break;");
                break;
            case SelectStmt sel:
                WriteSelect(sel);
                break;
            case LabelStmt l:
                body.AppendLine($"lbl_{Mangle.Name(l.Name)}:;");
                break;
            case GotoStmt g:
                Line($"dbrt::Tick(); goto lbl_{Mangle.Name(g.Label)};");
                break;
            case GosubStmt g:
            {
                int site = ++gosubSites;
                Line($"{gosubStack}.push_back({site}); goto lbl_{Mangle.Name(g.Label)};");
                body.AppendLine($"gosub_{site}:;");
                break;
            }
            case ReturnStmt:
                WriteReturn();
                break;
            case EndStmt:
                Line("dbrt::End();");
                break;
            case FunctionBarrierStmt:
                if (!lastWasBarrier)
                    Line("dbrt::HitFunction(); // the main program ran into a FUNCTION");
                lastWasBarrier = true;
                return;
            case ExitFunctionStmt ef:
                if (function?.ReturnType == null)
                    Line("return;");
                else if (ef.Value != null)
                    Line($"return {Convert(ef.Value, function.ReturnType)};");
                else
                    Line($"return {CppType(function.ReturnType)}{{}};");
                break;
            case DimStmt dim:
                if (dim.Variable == null || dim.Ignored)
                    break;
                Line($"{dim.Variable.CppName}.Dim({{ {string.Join(", ", dim.Sizes.Select(x => Convert(x, BasicType.Integer)))} }});");
                break;
            case UndimStmt u:
                if (u.Variable != null)
                    Line($"{u.Variable.CppName}.Undim();");
                break;
            case DeclareStmt d:
            {
                // a declaration sets the variable each time it runs (DBPro: to 0 or the given value)
                var v = d.Variable!;
                string value = d.Initial != null ? Convert(d.Initial, v.Type)
                    : v.Type.IsString ? "std::string()" : v.Type.IsUdt ? CppType(v.Type) + "{}" : "0";
                Line($"{v.CppName} = {value};");
                break;
            }
            case DataStmt:
                break;
            case ReadStmt r:
                foreach (var target in r.Targets)
                    Line($"dbrt::Read({Target(target)});");
                break;
            case RestoreStmt rs:
                Line($"dbrt::Restore({(rs.Label != null ? b.DataLabels[rs.Label] : 0)});");
                break;
            case IncStmt inc:
            {
                var t = inc.Target.Type;
                string amount = inc.Amount != null ? Convert(inc.Amount, t) : $"({t.Cpp})1";
                Line($"dbrt::{(inc.Decrement ? "Dec" : "Inc")}<{t.Cpp}>({Target(inc.Target)}, {amount});");
                break;
            }
            case PrintStmt pr:
                if (pr.Items.Count == 0)
                {
                    if (!pr.NoNewLine)
                        Line("dbrt::PrintEmpty();");
                    break;
                }
                for (int i = 0; i < pr.Items.Count; i++)
                {
                    bool newLine = i == pr.Items.Count - 1 && !pr.NoNewLine;
                    Line($"dbrt::PrintItem({PrintValue(pr.Items[i])}, {(newLine ? "true" : "false")});");
                }
                break;
            case InputStmt input:
                Line($"dbrt::Input({(input.Prompt != null ? Convert(input.Prompt, BasicType.String) : "std::string()")}, {Target(input.Target)});");
                break;
            case ArrayCommandStmt ac:
                WriteArrayCommand(ac);
                break;
            case BlockStmt block:
                WriteBlock(block.Body);
                break;
            case NopStmt:
                break;
            default:
                throw new CompileError(s.At, $"cannot translate {s.GetType().Name}");
        }
    }

    /// <summary>
    /// FOR v = a TO b STEP s, as DBPro builds it: v = a - s, then each pass v = v + s and the
    /// test; b and s are evaluated on every pass. A literal step decides the test's direction;
    /// otherwise the step's sign does (a step of 0 ends the loop at once).
    /// </summary>
    void WriteFor(ForStmt f)
    {
        var t = f.Variable.Type;
        string v = Target(f.Variable);
        Expr stepExpr = f.Step ?? new IntLiteral { At = f.At, Value = 1, Type = BasicType.Integer };
        string step = Convert(stepExpr, t);
        string to = Convert(f.To, t);
        Line($"{v} = dbrt::Sub<{t.Cpp}>({Convert(f.From, t)}, {step});");
        Open("for (;;)");
        if (debugger)
            Line("++dbrt::loopCount; // a breakpoint in the loop stops on each pass");
        Line($"{v} = dbrt::Add<{t.Cpp}>({v}, {step});");
        double? literal = stepExpr switch { IntLiteral i => i.Value, FloatLiteral fl => fl.Value, _ => null };
        if (literal is double l)
            Line(l >= 0 ? $"if (!({v} <= {to})) break;" : $"if (!({v} >= {to})) break;");
        else
            Line($"if (!(({step} > 0 && {v} <= {to}) || ({step} < 0 && {v} >= {to}))) break;");
        WriteBlock(f.Body);
        Close();
    }

    void WriteSelect(SelectStmt sel)
    {
        var t = sel.Value.Type;
        string temp = Temporary(t);
        Line($"{temp} = {Expression(sel.Value, false)};");
        bool first = true;
        foreach (var c in sel.Cases)
        {
            var tests = c.Values.Select(v => CaseTest(temp, t, v)).ToList();
            Open($"{(first ? "if" : "else if")} ({string.Join(" || ", tests)})");
            WriteBlock(c.Body);
            Close();
            first = false;
        }
        if (sel.Default != null)
        {
            if (first)
            {
                Open("");
            }
            else
                Open("else");
            WriteBlock(sel.Default);
            Close();
        }
    }

    /// <summary>
    /// A CASE value test. Strings compare as strings; a number compares with a literal of the
    /// same kind as a number, and with one of the other kind (float vs integer) by its bits.
    /// </summary>
    string CaseTest(string temp, BasicType t, Expr value)
    {
        if (t.IsString)
            return $"{temp} == {Expression(value, false)}";
        if (t.IsFloating == value.Type.IsFloating)
            return $"{temp} == {Convert(value, t)}";
        if (t.IsFloating)
            return $"dbrt::Bits((float){temp}) == (unsigned int)({Expression(value, false)})";
        return $"(unsigned int){temp} == dbrt::Bits((float)({Expression(value, false)}))";
    }

    void WriteReturn()
    {
        // RETURN without GOSUB ends the main program
        if (gosubStack == "" || scope.GosubSites.Count == 0)
        {
            Line("dbrt::End(); // RETURN without GOSUB");
            return;
        }
        Open("");
        Line($"if ({gosubStack}.empty()) dbrt::End();");
        Line($"int site = {gosubStack}.back();");
        Line($"{gosubStack}.pop_back();");
        Open("switch (site)");
        for (int i = 1; i <= scope.GosubSites.Count; i++)
            Line($"case {i}: goto gosub_{i};");
        Close();
        Close();
    }

    void WriteArrayCommand(ArrayCommandStmt ac)
    {
        string array = ArrayName(ac.Array);
        if (array == "")
            return;
        string arg = ac.Argument != null ? Convert(ac.Argument, BasicType.Integer) : "";
        string call = ac.Command switch
        {
            "ARRAY INSERT AT BOTTOM" => $"InsertAtBottom({arg})",
            "ARRAY INSERT AT TOP" => $"InsertAtTop({arg})",
            "ARRAY INSERT AT ELEMENT" => $"InsertAtElement({arg})",
            "ARRAY DELETE ELEMENT" => $"DeleteElement({arg})",
            "ARRAY INDEX TO TOP" => "IndexToTop()",
            "ARRAY INDEX TO BOTTOM" => "IndexToBottom()",
            "ARRAY INDEX TO QUEUE" => "IndexToQueue()",
            "ARRAY INDEX TO STACK" => "IndexToStack()",
            "NEXT ARRAY INDEX" => "Next()",
            "PREVIOUS ARRAY INDEX" => "Previous()",
            "EMPTY ARRAY" => "Empty()",
            "ADD TO QUEUE" => "AddToQueue()",
            "ADD TO STACK" => "AddToStack()",
            "REMOVE FROM QUEUE" => "RemoveFromQueue()",
            "REMOVE FROM STACK" => "RemoveFromStack()",
            _ => throw new CompileError(ac.At, $"cannot translate {ac.Command}"),
        };
        if (ac.Command == "ARRAY INSERT AT ELEMENT" && arg == "")
            throw new CompileError(ac.At, "ARRAY INSERT AT ELEMENT needs the element");
        Line($"{array}.{call};");
    }

    static string ArrayName(Expr e) => e switch
    {
        CallExpr { Array: { } a } => a.CppName,
        NameExpr { Variable: { IsArray: true } v } => v.CppName,
        _ => "",
    };

    // ------------------------------------------------------------------------------------------
    // expressions
    // ------------------------------------------------------------------------------------------
    string Condition(Expr e) => Expression(e, condition: true);

    /// <summary>An expression converted to a type (numbers only convert to numbers).</summary>
    string Convert(Expr e, BasicType to)
    {
        string text = Expression(e, false);
        return ConvertText(text, e.Type, to, e);
    }

    static string ConvertText(string text, BasicType from, BasicType to, Expr? e = null)
    {
        if (from == to || !from.IsNumeric || !to.IsNumeric)
            return text;
        // literals convert as literals
        if (e is IntLiteral i && to.IsFloating)
            return to.Kind == TypeKind.Float ? $"{i.Value}.0f" : $"{i.Value}.0";
        if (e is IntLiteral && to.Kind == TypeKind.Integer)
            return text;
        return $"dbrt::Num<{to.Cpp}>({text})";
    }

    string PrintValue(Expr e)
    {
        string text = Expression(e, false);
        if (e.Type.IsString)
            return text;
        if (e.Type.IsFloating)
            return e.Type.Kind == TypeKind.DoubleFloat ? text : $"(double){text}";
        return $"(long long){text}";
    }

    string Target(Expr e) => Expression(e, false);

    string Expression(Expr e, bool condition)
    {
        switch (e)
        {
            case IntLiteral i:
                return i.Type.Kind switch
                {
                    TypeKind.Dword => $"{(ulong)i.Value & 0xFFFFFFFF}u",
                    TypeKind.DoubleInteger => i.Value == long.MinValue ? "(-9223372036854775807LL - 1)" : $"{i.Value}LL",
                    _ => i.Value == int.MinValue ? "(-2147483647 - 1)" : i.Value.ToString(CultureInfo.InvariantCulture),
                };
            case FloatLiteral f:
            {
                string text = f.Value.ToString("R", CultureInfo.InvariantCulture);
                if (!text.Contains('.') && !text.Contains('E') && !text.Contains("Infinity") && !text.Contains("NaN"))
                    text += ".0";
                return f.Type.Kind == TypeKind.Float ? text + "f" : text;
            }
            case StringLiteral s:
                return Quote(s.Value) + "s";
            case NameExpr n:
                return n.Variable!.CppName;
            case CallExpr c:
                if (c.Array != null)
                {
                    if (c.Args.Count == 0)
                        return $"{c.Array.CppName}.Current()";
                    return $"{c.Array.CppName}({string.Join(", ", c.Args.Select(a => Expression(a, false)))})";
                }
                if (c.Function != null)
                {
                    var f = c.Function;
                    var args = new List<string>();
                    for (int i = 0; i < c.Args.Count && i < f.Params.Count; i++)
                        args.Add(Convert(c.Args[i], f.Params[i].Variable?.Type ?? f.Params[i].Type));
                    return $"{f.CppName}({string.Join(", ", args)})";
                }
                throw new CompileError(c.At, $"{c.Name} is not bound");
            case CommandExpr ce:
                if (ce.Function == null)
                    return $"dbrt::Missing<{CppType(ce.Type)}>({Quote(ce.Command.Name)})";
                return Call(ce.Command, ce.Function, ce.Args);
            case DerefExpr d:
                return $"dbrt::Deref<{d.Type.Cpp}>({Expression(d.Address, false)})";
            case FieldExpr fe:
                return $"{Expression(fe.Target, false)}.{Field(fe.Field)}";
            case UnaryExpr u:
                return Unary(u, condition);
            case BinaryExpr bin:
                return Binary(bin, condition);
            case ArrayFunctionExpr af:
            {
                string array = ArrayName(af.Array);
                return af.Function switch
                {
                    "ARRAY COUNT" => $"{array}.Count()",
                    "ARRAY INDEX VALID" => $"{array}.IndexValid()",
                    _ => TypeCode(af.Array.Type).ToString(CultureInfo.InvariantCulture),
                };
            }
        }
        throw new CompileError(e.At, $"cannot translate {e.GetType().Name}");
    }

    /// <summary>GET ARRAY TYPE: DBPro's type codes.</summary>
    static int TypeCode(BasicType t) => t.Kind switch
    {
        TypeKind.Integer => 1, TypeKind.Float => 2, TypeKind.String => 3, TypeKind.Boolean => 4, TypeKind.Byte => 5,
        TypeKind.Word => 6, TypeKind.Dword => 7, TypeKind.DoubleFloat => 8, TypeKind.DoubleInteger => 9, _ => 1001,
    };

    string Unary(UnaryExpr u, bool condition)
    {
        var t = u.Type;
        switch (u.Op)
        {
            case "-":
                return $"dbrt::Neg<{t.Cpp}>({Convert(u.Operand, t)})";
            case "NOT" when condition:
                // NOT in an IF, WHILE or UNTIL condition is a logical not (DBPro inverts the jump)
                return $"!({Expression(u.Operand, true)})";
            default:
            {
                // NOT as a value and .. are bitwise
                var ot = u.Operand.Type.IsIntegral ? u.Operand.Type : BasicType.Integer;
                return $"({t.Cpp})(~{ConvertText(Expression(u.Operand, false), u.Operand.Type, ot, u.Operand)})";
            }
        }
    }

    string Binary(BinaryExpr e, bool condition)
    {
        var l = e.Left.Type;
        var r = e.Right.Type;
        switch (e.Op)
        {
            case "=": case "<>": case "<": case ">": case "<=": case ">=":
            {
                string op = e.Op == "=" ? "==" : e.Op == "<>" ? "!=" : e.Op;
                if (l.IsString)
                    return $"(int)(dbrt::Compare({Expression(e.Left, false)}, {Expression(e.Right, false)}) {op} 0)";
                var t = Binder.Promote(l, r);
                return $"(int)({Convert(e.Left, t)} {op} {Convert(e.Right, t)})";
            }
            case "+" when l.IsString:
                return $"({Expression(e.Left, false)} + {Expression(e.Right, false)})";
            case "AND": case "OR": case "XOR": case "&&": case "||": case "~~":
            {
                // bitwise, both sides always evaluated
                var t = e.Type;
                string op = e.Op switch { "AND" or "&&" => "&", "OR" or "||" => "|", _ => "^" };
                string left = ConvertText(Expression(e.Left, condition && e.Op is "AND" or "OR"), l, t, e.Left);
                string right = ConvertText(Expression(e.Right, condition && e.Op is "AND" or "OR"), r, t, e.Right);
                return $"({t.Cpp})({left} {op} {right})";
            }
            case "..":
            {
                // a .. b: the bits of b inverted
                var t = e.Type;
                return $"({t.Cpp})(~{ConvertText(Expression(e.Right, false), r, t, e.Right)})";
            }
            case "<<": case ">>":
            {
                var t = e.Type;
                string fn = e.Op == "<<" ? "Shl" : "Shr";
                return $"dbrt::{fn}<{t.Cpp}>({ConvertText(Expression(e.Left, false), l, t, e.Left)}, (long long){Expression(e.Right, false)})";
            }
        }
        {
            var t = e.Type;
            string fn = e.Op switch
            {
                "+" => "Add", "-" => "Sub", "*" => "Mul", "/" or "DIV" => "Div", "MOD" => "Mod", "^" => "Pow",
                _ => throw new CompileError(e.At, $"operator {e.Op} is not supported"),
            };
            string left = Convert(e.Left, t);
            string right = Convert(e.Right, t);
            if (t.IsFloating && fn is "Add" or "Sub" or "Mul")
                return $"({left} {e.Op} {right})";
            return $"dbrt::{fn}<{t.Cpp}>({left}, {right})";
        }
    }

    /// <summary>A call of a DarkGameKit function, with each argument converted to its parameter type.</summary>
    string Call(Command command, CppFunction f, List<Expr> args)
    {
        var list = new List<string>();
        for (int i = 0; i < args.Count; i++)
        {
            var p = f.Params[i];
            var a = args[i];
            if (p.IsOutput)
            {
                string variable = Expression(a, false);
                if (p.Type.IsString)
                    list.Add(p.CppType == "char*" ? $"dbrt::StringOut({variable})" : p.IsPointer ? $"&{variable}" : variable);
                else if (a.Type == p.Type && CppType(a.Type) == p.CppType.TrimEnd('*', '&'))
                    list.Add(p.IsPointer ? $"&{variable}" : variable);
                else
                    list.Add($"dbrt::NumberOut<{p.CppType.TrimEnd('*', '&')}, {CppType(a.Type)}>({variable})");
                continue;
            }
            if (p.Type.IsString)
            {
                string s = Expression(a, false);
                string ct = p.CppType;
                if (ct == "const char*")
                    list.Add(a is StringLiteral lit ? Quote(lit.Value) : $"({s}).c_str()");
                else if (ct == "char*")
                    list.Add($"dbrt::C({s})");
                else
                    list.Add(s);
                continue;
            }
            string value = Expression(a, false);
            if (p.CppType == "uintptr_t")
                list.Add($"dbrt::Ptr64(dbrt::Num<unsigned int>({value}))"); // a 32-bit address of the program
            else if (a.Type.Kind == p.Type.Kind && CppType(a.Type) == p.CppType)
                list.Add(value);
            else if (a is IntLiteral lit2 && p.Type.IsIntegral && p.CppType is "int" or "unsigned int" or "DWORD")
                list.Add(lit2.Type.Kind == TypeKind.Dword || p.CppType != "int" ? $"({p.CppType}){value}" : value);
            else if (a is IntLiteral lit3 && p.Type.Kind == TypeKind.Float)
                list.Add($"{lit3.Value}.0f");
            else
                list.Add($"dbrt::Num<{p.CppType}>({value})");
        }
        string call = $"{f.Name}({string.Join(", ", list)})";
        if (f.Returns == null)
            return call;
        if (f.Returns.IsString)
            return $"dbrt::S({call})";
        if (f.ReturnCpp == "uintptr_t")
            return $"dbrt::Ptr32({call})";
        if (f.ReturnCpp != f.Returns.Cpp)
            return $"({f.Returns.Cpp}){call}";
        return call;
    }

    /// <summary>A C++ string literal (Latin-1 bytes beyond ASCII as octal escapes).</summary>
    static string Quote(string text)
    {
        var sb = new StringBuilder("\"");
        foreach (char c in text)
        {
            if (c == '"' || c == '\\')
                sb.Append('\\').Append(c);
            else if (c == '?')
                sb.Append("\\?"); // no trigraphs
            else if (c < 32 || c > 126)
                sb.Append('\\').Append(System.Convert.ToString((int)c & 0xFF, 8).PadLeft(3, '0'));
            else
                sb.Append(c);
        }
        return sb.Append('"').ToString();
    }
}
