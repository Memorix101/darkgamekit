namespace DarkBasicCompiler;

/// <summary>
/// Builds the syntax tree of a DBPro program. Statements end at a line break or ':'.
/// Commands are recognised by their words (longest name first), so MAKE OBJECT CUBE 1,10
/// and OBJECT POSITION X(1) need no lookup of their own.
/// </summary>
sealed class Parser
{
    readonly List<Token> t;
    readonly CommandTable commands;
    readonly Diagnostics diag;
    readonly Program program;
    int p;

    // words that start a statement of the language (checked before one-word commands)
    static readonly HashSet<string> Keywords = new()
    {
        "IF", "THEN", "ELSE", "ENDIF", "FOR", "TO", "STEP", "NEXT", "WHILE", "ENDWHILE", "REPEAT", "UNTIL",
        "DO", "LOOP", "EXIT", "SELECT", "CASE", "ENDCASE", "ENDSELECT", "GOTO", "GOSUB", "RETURN", "END",
        "FUNCTION", "ENDFUNCTION", "EXITFUNCTION", "DIM", "UNDIM", "GLOBAL", "LOCAL", "TYPE", "ENDTYPE", "AS",
        "DATA", "READ", "RESTORE", "INC", "DEC", "PRINT", "INPUT", "AND", "OR", "NOT", "XOR", "MOD", "DIV",
        "#INCLUDE", "#CONSTANT",
    };

    // DBPro's other reserved words: never labels or variables
    static readonly HashSet<string> Reserved = new() { "SYNC", "BOOLEAN", "BYTE", "WORD", "DWORD", "INTEGER", "FLOAT", "STRING", "DOUBLE", "REMEND" };

    // the array commands, which the compiler translates itself
    static readonly string[][] ArrayStatements =
    {
        new[] { "ARRAY", "INSERT", "AT", "BOTTOM" }, new[] { "ARRAY", "INSERT", "AT", "TOP" },
        new[] { "ARRAY", "INSERT", "AT", "ELEMENT" }, new[] { "ARRAY", "DELETE", "ELEMENT" },
        new[] { "ARRAY", "INDEX", "TO", "TOP" }, new[] { "ARRAY", "INDEX", "TO", "BOTTOM" },
        new[] { "ARRAY", "INDEX", "TO", "QUEUE" }, new[] { "ARRAY", "INDEX", "TO", "STACK" },
        new[] { "NEXT", "ARRAY", "INDEX" }, new[] { "PREVIOUS", "ARRAY", "INDEX" }, new[] { "EMPTY", "ARRAY" },
        new[] { "ADD", "TO", "QUEUE" }, new[] { "ADD", "TO", "STACK" }, new[] { "REMOVE", "FROM", "QUEUE" },
        new[] { "REMOVE", "FROM", "STACK" },
    };

    static readonly string[][] ArrayFunctions =
    {
        new[] { "ARRAY", "COUNT" }, new[] { "ARRAY", "INDEX", "VALID" }, new[] { "GET", "ARRAY", "TYPE" },
    };

    Parser(List<Token> tokens, CommandTable commands, Diagnostics diag, Program program)
    {
        t = tokens;
        this.commands = commands;
        this.diag = diag;
        this.program = program;
    }

    /// <summary>Parses one file into the program: its statements go to <paramref name="into"/>.</summary>
    public static void Parse(List<Token> tokens, CommandTable commands, Diagnostics diag, Program program, List<Stmt> into)
    {
        var parser = new Parser(tokens, commands, diag, program);
        parser.ParseFile(into);
    }

    // ------------------------------------------------------------------------------------------
    // tokens
    // ------------------------------------------------------------------------------------------
    Token Cur => t[p];
    Token PeekTok(int ahead = 1) => t[Math.Min(p + ahead, t.Count - 1)];
    bool AtWord(string w) => Cur.Kind == TokenKind.Word && Cur.Text == w;
    bool AtOp(string op) => Cur.Kind == TokenKind.Operator && Cur.Text == op;
    bool AtEnd => Cur.Kind is TokenKind.NewLine or TokenKind.Colon or TokenKind.End;
    Token Advance() => t[p < t.Count - 1 ? p++ : p];

    bool AcceptWord(string w)
    {
        if (!AtWord(w))
            return false;
        p++;
        return true;
    }

    bool AcceptOp(string op)
    {
        if (!AtOp(op))
            return false;
        p++;
        return true;
    }

    CompileError Error(string message) => new(Cur.At, message);

    void ExpectOp(string op)
    {
        if (!AcceptOp(op))
            throw Error($"'{op}' expected, found {Cur}");
    }

    void ExpectWord(string w)
    {
        if (!AcceptWord(w))
            throw Error($"{w} expected, found {Cur}");
    }

    string ExpectName()
    {
        if (Cur.Kind != TokenKind.Word || Keywords.Contains(Cur.Text))
            throw Error($"name expected, found {Cur}");
        return Advance().Text;
    }

    /// <summary>Skips to the end of the line after an error, so parsing can go on.</summary>
    void Recover()
    {
        while (Cur.Kind is not (TokenKind.NewLine or TokenKind.End))
            p++;
    }

    bool AtLineStart => p == 0 || t[p - 1].Kind == TokenKind.NewLine;

    // ------------------------------------------------------------------------------------------
    // blocks
    // ------------------------------------------------------------------------------------------
    void ParseFile(List<Stmt> into)
    {
        while (Cur.Kind != TokenKind.End)
        {
            if (Cur.Kind is TokenKind.NewLine or TokenKind.Colon)
            {
                p++;
                continue;
            }
            try
            {
                if (AtWord("FUNCTION"))
                {
                    // the main program must not run into a function (DBPro stops with an error there)
                    into.Add(new FunctionBarrierStmt { At = Cur.At });
                    ParseFunction();
                }
                else if (AtWord("TYPE") && PeekTok().Kind == TokenKind.Word)
                    ParseType();
                else
                {
                    var s = ParseStatement();
                    if (s != null)
                        into.Add(s);
                    EndOfStatement();
                }
            }
            catch (CompileError e)
            {
                diag.Error(e.Location, e.Message);
                Recover();
            }
        }
    }

    void EndOfStatement()
    {
        if (Cur.Kind is TokenKind.NewLine or TokenKind.Colon or TokenKind.End)
            return;
        if (AtWord("ELSE") || AtWord("ENDIF"))
            return; // ends a one-line IF
        throw Error($"unexpected {Cur}");
    }

    /// <summary>Statements up to one of the end words (not consumed).</summary>
    List<Stmt> ParseBlock(params string[] ends)
    {
        var list = new List<Stmt>();
        while (true)
        {
            if (Cur.Kind is TokenKind.NewLine or TokenKind.Colon)
            {
                p++;
                continue;
            }
            if (Cur.Kind == TokenKind.End)
                throw Error($"{string.Join(" or ", ends)} expected before the end of the file");
            if (Cur.Kind == TokenKind.Word && ends.Contains(Cur.Text) && !IsCommandStart())
                return list;
            if (AtWord("FUNCTION"))
                throw Error("FUNCTION inside a block (an ENDIF, NEXT, LOOP or similar is missing)");
            try
            {
                var s = ParseStatement();
                if (s != null)
                    list.Add(s);
                EndOfStatement();
            }
            catch (CompileError e)
            {
                diag.Error(e.Location, e.Message);
                Recover();
            }
        }
    }

    /// <summary>True when the words here are a command with more than one word (LOOP OBJECT, EXIT PROMPT).</summary>
    bool IsCommandStart() =>
        MatchCommand(statement: true, multiWordOnly: true) != null || ArrayStatements.Any(WordsAt);

    // ------------------------------------------------------------------------------------------
    // declarations
    // ------------------------------------------------------------------------------------------
    void ParseFunction()
    {
        var at = Cur.At;
        ExpectWord("FUNCTION");
        var f = new FunctionDecl { At = at, Name = ExpectName() };
        if (AcceptOp("("))
        {
            if (!AtOp(")"))
                do
                {
                    var pat = Cur.At;
                    string name = ExpectName();
                    bool isArray = false;
                    if (AtOp("("))
                        throw Error("arrays cannot be passed to functions (DBPro): use a global array");
                    var type = AcceptWord("AS") ? ParseTypeName() : BasicType.FromSuffix(name);
                    f.Params.Add(new ParamDecl { At = pat, Name = name, Type = type, IsArray = isArray });
                } while (AcceptOp(","));
            ExpectOp(")");
        }
        if (program.Functions.Any(o => o.Name == f.Name))
            diag.Error(at, $"function {f.Name} is declared twice");
        program.Functions.Add(f);

        while (true)
        {
            if (Cur.Kind is TokenKind.NewLine or TokenKind.Colon)
            {
                p++;
                continue;
            }
            if (Cur.Kind == TokenKind.End)
                throw new CompileError(at, $"ENDFUNCTION missing for function {f.Name}");
            if (AtWord("ENDFUNCTION"))
            {
                p++;
                if (!AtEnd)
                    f.ReturnValue = ParseExpression();
                return;
            }
            if (AtWord("FUNCTION"))
                throw new CompileError(at, $"ENDFUNCTION missing for function {f.Name}");
            try
            {
                var s = ParseStatement();
                if (s != null)
                    f.Body.Add(s);
                EndOfStatement();
            }
            catch (CompileError e)
            {
                diag.Error(e.Location, e.Message);
                Recover();
            }
        }
    }

    void ParseType()
    {
        var at = Cur.At;
        ExpectWord("TYPE");
        var type = new TypeDecl { At = at, Name = ExpectName() };
        if (program.Types.Any(o => o.Name == type.Name))
            diag.Error(at, $"type {type.Name} is declared twice");
        program.Types.Add(type);
        while (true)
        {
            if (Cur.Kind is TokenKind.NewLine or TokenKind.Colon)
            {
                p++;
                continue;
            }
            if (Cur.Kind == TokenKind.End)
                throw new CompileError(at, $"ENDTYPE missing for type {type.Name}");
            if (AcceptWord("ENDTYPE"))
                return;
            var fat = Cur.At;
            string name = ExpectName();
            var ft = AcceptWord("AS") ? ParseTypeName() : BasicType.FromSuffix(name);
            if (type.Fields.Any(f => f.Name == name))
                diag.Error(fat, $"field {name} is declared twice in type {type.Name}");
            type.Fields.Add(new FieldDecl(fat, name, ft));
        }
    }

    BasicType ParseTypeName()
    {
        string name = ExpectName();
        if (name == "DOUBLE" && Cur.Kind == TokenKind.Word && Cur.Text is "FLOAT" or "INTEGER")
            name += " " + Advance().Text;
        return BasicType.FromName(name) ?? BasicType.Udt(name);
    }

    // ------------------------------------------------------------------------------------------
    // statements
    // ------------------------------------------------------------------------------------------
    Stmt? ParseStatement()
    {
        var at = Cur.At;
        var tok = Cur;
        if (tok.Is("*"))
        {
            // *address = value
            var derefTarget = ParseDeref();
            ExpectOp("=");
            return new AssignStmt { At = at, Target = derefTarget, Value = ParseExpression() };
        }
        if (tok.Kind != TokenKind.Word)
            throw Error($"statement expected, found {tok}");

        // label: - a name directly followed by ':' (no space: "cls:" is a label, "cls :" the command)
        if (PeekTok().Kind == TokenKind.Colon && PeekTok().Text == ":" && !PeekTok().SpaceBefore
            && !Keywords.Contains(tok.Text) && !Reserved.Contains(tok.Text) && !tok.Text.EndsWith('$') && !tok.Text.EndsWith('#'))
        {
            p++;
            return new LabelStmt { At = at, Name = tok.Text };
        }

        // commands of more than one word come first: LOOP OBJECT, EXIT PROMPT, NEXT ARRAY INDEX
        if (ParseArrayStatement() is { } arrayStmt)
            return arrayStmt;
        var multi = MatchCommand(statement: true, multiWordOnly: true);
        if (multi != null)
            return ParseCommandStatement(multi, at);

        switch (tok.Text)
        {
            case "IF": return ParseIf();
            case "FOR": return ParseFor();
            case "WHILE":
            {
                p++;
                var cond = ParseExpression();
                var body = ParseBlock("ENDWHILE");
                ExpectWord("ENDWHILE");
                return new WhileStmt { At = at, Condition = cond, Body = body };
            }
            case "REPEAT":
            {
                p++;
                var body = ParseBlock("UNTIL");
                ExpectWord("UNTIL");
                return new RepeatStmt { At = at, Body = body, Condition = ParseExpression() };
            }
            case "DO":
            {
                p++;
                var body = ParseBlock("LOOP");
                ExpectWord("LOOP");
                return new DoStmt { At = at, Body = body };
            }
            case "EXIT": p++; return new ExitStmt { At = at };
            case "SELECT": return ParseSelect();
            case "GOTO": p++; return new GotoStmt { At = at, Label = ExpectName() };
            case "GOSUB": p++; return new GosubStmt { At = at, Label = ExpectName() };
            case "RETURN": p++; return new ReturnStmt { At = at };
            case "END": p++; return new EndStmt { At = at };
            case "EXITFUNCTION":
                p++;
                return new ExitFunctionStmt { At = at, Value = AtEnd || AtWord("ELSE") ? null : ParseExpression() };
            case "DIM": p++; return ParseDim(at, Scope.Default);
            case "UNDIM":
            {
                p++;
                string name = ExpectName();
                if (AcceptOp("("))
                {
                    while (!AtOp(")") && !AtEnd)
                        p++;
                    ExpectOp(")");
                }
                return new UndimStmt { At = at, Name = name };
            }
            case "GLOBAL":
            case "LOCAL":
            {
                p++;
                var scope = tok.Text == "GLOBAL" ? Scope.Global : Scope.Local;
                if (AcceptWord("DIM"))
                    return ParseDim(at, scope);
                return ParseDeclaration(at, scope);
            }
            case "DATA":
            {
                p++;
                var values = new List<Expr>();
                if (!AtEnd)
                    do values.Add(ParseExpression()); while (AcceptOp(","));
                return new DataStmt { At = at, Values = values };
            }
            case "READ":
            {
                p++;
                var targets = new List<Expr>();
                do targets.Add(ParseTarget()); while (AcceptOp(","));
                return new ReadStmt { At = at, Targets = targets };
            }
            case "RESTORE":
                p++;
                return new RestoreStmt { At = at, Label = AtEnd ? null : ExpectName() };
            case "INC":
            case "DEC":
            {
                p++;
                var incTarget = ParseTarget();
                Expr? amount = AcceptOp(",") ? ParseExpression() : null;
                return new IncStmt { At = at, Target = incTarget, Amount = amount, Decrement = tok.Text == "DEC" };
            }
            case "PRINT": return ParsePrint();
            case "INPUT":
            {
                p++;
                Expr? prompt = null;
                if (Cur.Kind == TokenKind.String)
                {
                    prompt = ParsePrimary();
                    if (!AcceptOp(",") && !AcceptOp(";"))
                        throw Error("',' expected after the INPUT prompt");
                }
                return new InputStmt { At = at, Prompt = prompt, Target = ParseTarget() };
            }
            case "#INCLUDE":
            case "#CONSTANT":
                // handled before parsing (Compiler.Preprocess); left-overs are malformed
                throw Error($"{tok.Text} must stand at the start of a line with its value");
            case "ELSE": case "ENDIF": case "NEXT": case "ENDWHILE": case "UNTIL": case "LOOP":
            case "CASE": case "ENDCASE": case "ENDSELECT": case "ENDFUNCTION": case "ENDTYPE":
                throw Error($"{tok.Text} without its opening statement");
            case "TYPE":
                throw Error("TYPE needs a name");
        }

        // one-word commands (CLS, SYNC, WAIT KEY is two)
        var single = MatchCommand(statement: true, multiWordOnly: false);
        if (single != null && !(PeekTok().Kind == TokenKind.Operator && PeekTok().Text is "=" or "." or "("
                                 && !single.CanBeStatement))
            return ParseCommandStatement(single, at);

        // name AS type
        if (PeekTok().Is("AS"))
            return ParseDeclaration(at, Scope.Default);

        // assignment or a call of a user function
        var target = ParseTarget();
        if (AcceptOp("="))
            return new AssignStmt { At = at, Target = target, Value = ParseExpression() };
        if (target is CallExpr call)
            return new CallStmt { At = at, Call = call };
        if (target is NameExpr n)
            // a function without brackets, as DBPro allowed: name
            return new CallStmt { At = at, Call = new CallExpr { At = at, Name = n.Name, Args = new List<Expr>(), EmptyBrackets = true } };
        throw new CompileError(at, "'=' expected");
    }

    Stmt ParseDeclaration(Location at, Scope scope)
    {
        // GLOBAL a, b AS float = 1 : each name its own declaration
        var list = new List<Stmt>();
        do
        {
            var nat = Cur.At;
            string name = ExpectName();
            if (AtOp("("))
            {
                // GLOBAL a(10): an array
                list.Add(ParseDimRest(nat, name, scope));
                continue;
            }
            BasicType? type = AcceptWord("AS") ? ParseTypeName() : null;
            Expr? initial = AcceptOp("=") ? ParseExpression() : null;
            list.Add(new DeclareStmt { At = nat, Name = name, DeclaredType = type, Scope = scope, Initial = initial });
        } while (AcceptOp(","));
        return list.Count == 1 ? list[0] : new BlockStmt { At = at, Body = list };
    }

    Stmt ParseDim(Location at, Scope scope)
    {
        var list = new List<Stmt>();
        do
        {
            var nat = Cur.At;
            list.Add(ParseDimRest(nat, ExpectName(), scope));
        } while (AcceptOp(","));
        return list.Count == 1 ? list[0] : new BlockStmt { At = at, Body = list };
    }

    DimStmt ParseDimRest(Location at, string name, Scope scope)
    {
        var sizes = new List<Expr>();
        ExpectOp("(");
        if (!AtOp(")"))
            do sizes.Add(ParseExpression()); while (AcceptOp(","));
        ExpectOp(")");
        BasicType? type = AcceptWord("AS") ? ParseTypeName() : null;
        return new DimStmt { At = at, Name = name, Sizes = sizes, DeclaredType = type, Scope = scope };
    }

    Stmt ParseIf()
    {
        var at = Cur.At;
        ExpectWord("IF");
        var cond = ParseExpression();
        if (AcceptWord("THEN"))
        {
            // one line: IF a THEN b : c ELSE d : e
            var then = ParseLine();
            List<Stmt>? els = null;
            if (AcceptWord("ELSE"))
                els = ParseLine();
            AcceptWord("ENDIF"); // tolerated at the end of a one-line IF
            return new IfStmt { At = at, Condition = cond, Then = then, Else = els };
        }
        if (Cur.Kind is not (TokenKind.NewLine or TokenKind.Colon or TokenKind.End))
            throw Error($"THEN or the end of the line expected after the IF condition, found {Cur}");
        var body = ParseBlock("ELSE", "ENDIF");
        var stmt = new IfStmt { At = at, Condition = cond, Then = body };
        if (AcceptWord("ELSE"))
            stmt.Else = ParseBlock("ENDIF");
        ExpectWord("ENDIF");
        return stmt;
    }

    /// <summary>The statements of a one-line IF: up to the line break or ELSE.</summary>
    List<Stmt> ParseLine()
    {
        var list = new List<Stmt>();
        while (true)
        {
            if (Cur.Kind is TokenKind.NewLine or TokenKind.End || AtWord("ELSE") || AtWord("ENDIF"))
                return list;
            if (Cur.Kind == TokenKind.Colon)
            {
                p++;
                continue;
            }
            var s = ParseStatement();
            if (s != null)
                list.Add(s);
            EndOfStatement();
        }
    }

    Stmt ParseFor()
    {
        var at = Cur.At;
        ExpectWord("FOR");
        var variable = ParseTarget();
        ExpectOp("=");
        var from = ParseExpression();
        ExpectWord("TO");
        var to = ParseExpression();
        Expr? step = AcceptWord("STEP") ? ParseExpression() : null;
        var body = ParseBlock("NEXT");
        ExpectWord("NEXT");
        if (!AtEnd && !AtWord("ELSE"))
            ParseTarget(); // NEXT i: the name is optional and not checked, as in DBPro
        return new ForStmt { At = at, Variable = variable, From = from, To = to, Step = step, Body = body };
    }

    Stmt ParseSelect()
    {
        var at = Cur.At;
        ExpectWord("SELECT");
        var stmt = new SelectStmt { At = at, Value = ParseExpression() };
        while (true)
        {
            if (Cur.Kind is TokenKind.NewLine or TokenKind.Colon)
            {
                p++;
                continue;
            }
            if (AcceptWord("ENDSELECT"))
                return stmt;
            var cat = Cur.At;
            if (!AcceptWord("CASE"))
                throw Error($"CASE or ENDSELECT expected, found {Cur}");
            if (AcceptWord("DEFAULT"))
            {
                var body = ParseBlock("ENDCASE");
                ExpectWord("ENDCASE");
                if (stmt.Default != null)
                    diag.Error(cat, "CASE DEFAULT appears twice");
                stmt.Default = body;
                continue;
            }
            var values = new List<Expr>();
            do values.Add(ParseExpression()); while (AcceptOp(","));
            var caseBody = ParseBlock("ENDCASE");
            ExpectWord("ENDCASE");
            stmt.Cases.Add(new CaseClause { At = cat, Values = values, Body = caseBody });
        }
    }

    Stmt ParsePrint()
    {
        var at = Cur.At;
        ExpectWord("PRINT");
        var items = new List<Expr>();
        bool noNewLine = false;
        while (!AtEnd && !AtWord("ELSE"))
        {
            items.Add(ParseExpression());
            noNewLine = false;
            if (AcceptOp(";") || AcceptOp(","))
                noNewLine = true;
            else
                break;
        }
        return new PrintStmt { At = at, Items = items, NoNewLine = noNewLine };
    }

    Stmt ParseCommandStatement(Command command, Location at)
    {
        p += command.Words.Length;
        return new CommandStmt { At = at, Command = command, Args = ParseCommandArgs() };
    }

    /// <summary>The arguments of a command statement: a, b, c or (a, b, c).</summary>
    List<Expr> ParseCommandArgs()
    {
        var args = new List<Expr>();
        if (AtEnd || AtWord("ELSE"))
            return args;
        if (AtOp("("))
        {
            // (a, b) - but (a + 1) * 2, b is a first argument that starts with a bracket
            int save = p;
            p++;
            var inner = new List<Expr>();
            bool ok = true;
            try
            {
                if (!AtOp(")"))
                    do inner.Add(ParseExpression()); while (AcceptOp(","));
                ok = AcceptOp(")") && (AtEnd || AtWord("ELSE"));
            }
            catch (CompileError)
            {
                ok = false;
            }
            if (ok)
                return inner;
            p = save;
        }
        do args.Add(ParseExpression()); while (AcceptOp(","));
        return args;
    }

    Stmt? ParseArrayStatement()
    {
        foreach (var words in ArrayStatements)
        {
            if (!WordsAt(words))
                continue;
            var at = Cur.At;
            p += words.Length;
            bool paren = AcceptOp("(");
            var array = ParseTarget();
            Expr? arg = AcceptOp(",") ? ParseExpression() : null;
            if (paren)
                ExpectOp(")");
            return new ArrayCommandStmt { At = at, Command = string.Join(' ', words), Array = array, Argument = arg };
        }
        return null;
    }

    bool WordsAt(string[] words)
    {
        for (int i = 0; i < words.Length; i++)
        {
            var tok = PeekTok(i);
            if (tok.Kind != TokenKind.Word || tok.Text != words[i])
                return false;
        }
        return true;
    }

    /// <summary>The longest command whose words start here.</summary>
    Command? MatchCommand(bool statement, bool multiWordOnly)
    {
        if (Cur.Kind != TokenKind.Word)
            return null;
        foreach (var c in commands.StartingWith(Cur.Text))
        {
            if (multiWordOnly && c.Words.Length < 2)
                continue;
            if (statement ? !c.CanBeStatement : !c.CanReturn)
                continue;
            if (WordsAt(c.Words))
                return c;
        }
        return null;
    }

    // ------------------------------------------------------------------------------------------
    // expressions
    // ------------------------------------------------------------------------------------------
    /// <summary>A variable, array element or field: what can stand left of '='.</summary>
    Expr ParseTarget()
    {
        var at = Cur.At;
        string name = ExpectName();
        Expr e;
        if (AcceptOp("("))
        {
            var args = new List<Expr>();
            if (!AtOp(")"))
                do args.Add(ParseExpression()); while (AcceptOp(","));
            ExpectOp(")");
            e = new CallExpr { At = at, Name = name, Args = args, EmptyBrackets = args.Count == 0 };
        }
        else
            e = new NameExpr { At = at, Name = name };
        return ParseFields(e);
    }

    Expr ParseFields(Expr e)
    {
        while (AtOp(".") && PeekTok().Kind == TokenKind.Word)
        {
            p++;
            var at = Cur.At;
            e = new FieldExpr { At = at, Target = e, Field = Advance().Text };
        }
        return e;
    }

    // DBPro's operator priorities (MathOp.cpp CheckForSymbol), loosest first. Every operator has
    // a level of its own, so a*b/c is a*(b/c) and a+b-c is a+(b-c); all are left-associative.
    // NOT (between OR and XOR) is handled in ParseNot.
    static readonly string[][] Levels =
    {
        new[] { "XOR" },
        new[] { "OR" },
        new[] { "AND" },
        new[] { ".." },
        new[] { "~~" },
        new[] { "||" },
        new[] { "&&" },
        new[] { "=" },
        new[] { "<" },
        new[] { ">" },
        new[] { "<=" },
        new[] { ">=" },
        new[] { "<>" },
        new[] { "<<" },
        new[] { ">>" },
        new[] { "+" },
        new[] { "-" },
        new[] { "*", "MOD", "%%", "DIV" },
        new[] { "/" },
        new[] { "^" },
    };

    const int OrLevel = 1;

    public Expr ParseExpression() => ParseLevel(0);

    Expr ParseLevel(int level)
    {
        if (level == Levels.Length)
            return ParseUnary();
        var left = level == 0 ? ParseNot() : ParseLevel(level + 1);
        while (true)
        {
            string? op = null;
            foreach (var o in Levels[level])
                if ((Cur.Kind == TokenKind.Operator || Cur.Kind == TokenKind.Word) && Cur.Text == o)
                    op = o;
            if (op == null)
                return left;
            var at = Advance().At;
            if (op == "%%")
                op = "MOD";
            var right = level == 0 ? ParseNot() : ParseLevel(level + 1);
            left = new BinaryExpr { At = at, Op = op, Left = left, Right = right };
        }
    }

    /// <summary>NOT binds looser than AND and OR: NOT a AND b is NOT (a AND b).</summary>
    Expr ParseNot()
    {
        if (AtWord("NOT"))
        {
            var at = Advance().At;
            return new UnaryExpr { At = at, Op = "NOT", Operand = ParseNot() };
        }
        return ParseLevel(OrLevel);
    }

    Expr ParseUnary()
    {
        if (AtOp("-"))
        {
            // -x binds tightest: -a^2 is (-a)^2; -5 is a literal
            var at = Advance().At;
            var operand = ParseUnary();
            return operand switch
            {
                IntLiteral i => new IntLiteral { At = at, Value = -i.Value, Radix = i.Radix },
                FloatLiteral f => new FloatLiteral { At = at, Value = -f.Value, Text = "-" + f.Text },
                _ => new UnaryExpr { At = at, Op = "-", Operand = operand },
            };
        }
        if (AtOp("+"))
        {
            p++;
            return ParseUnary();
        }
        if (AtWord("NOT"))
            return ParseNot();
        if (AtOp(".."))
        {
            var at = Advance().At;
            return new UnaryExpr { At = at, Op = "..", Operand = ParseUnary() };
        }
        if (AtOp("*"))
            return ParseDeref();
        return ParsePrimary();
    }

    /// <summary>*variable: memory at the address the variable holds (DBPro's indirect variables).</summary>
    Expr ParseDeref()
    {
        var at = Advance().At;
        return new DerefExpr { At = at, Address = ParseTarget() };
    }

    Expr ParsePrimary()
    {
        var tok = Cur;
        var at = tok.At;
        switch (tok.Kind)
        {
            case TokenKind.Integer:
                p++;
                return new IntLiteral { At = at, Value = tok.IntValue, Radix = char.IsAsciiDigit(tok.Text[0]) && !tok.Text.StartsWith("0x", StringComparison.OrdinalIgnoreCase) && !tok.Text.StartsWith("0c", StringComparison.OrdinalIgnoreCase) ? 10 : 16 };
            case TokenKind.Float:
                p++;
                return new FloatLiteral { At = at, Value = tok.FloatValue, Text = tok.Text };
            case TokenKind.String:
                p++;
                return new StringLiteral { At = at, Value = tok.Text };
            case TokenKind.Operator when tok.Text == "(":
            {
                p++;
                var e = ParseExpression();
                ExpectOp(")");
                return e;
            }
            case TokenKind.Word:
            {
                foreach (var words in ArrayFunctions)
                    if (WordsAt(words))
                    {
                        p += words.Length;
                        ExpectOp("(");
                        var array = ParseTarget();
                        ExpectOp(")");
                        return new ArrayFunctionExpr { At = at, Function = string.Join(' ', words), Array = array };
                    }
                // a command that returns a value: its name and brackets, also without parameters (TIMER())
                var command = MatchCommand(statement: false, multiWordOnly: false);
                if (command != null && AtCommandCall(command.Words.Length))
                {
                    p += command.Words.Length;
                    var args = new List<Expr>();
                    ExpectOp("(");
                    if (!AtOp(")"))
                        do args.Add(ParseExpression()); while (AcceptOp(","));
                    ExpectOp(")");
                    return ParseFields(new CommandExpr { At = at, Command = command, Args = args });
                }
                if (Keywords.Contains(tok.Text))
                    throw Error($"value expected, found {tok.Text}");
                return ParseTarget();
            }
        }
        throw Error($"value expected, found {tok}");
    }

    bool AtCommandCall(int words) => PeekTok(words).Is("(");
}

/// <summary>Several statements from one line (GLOBAL a, b).</summary>
sealed class BlockStmt : Stmt { public required List<Stmt> Body; }

/// <summary>Where a FUNCTION stands in the main program: running into it ends the program.</summary>
sealed class FunctionBarrierStmt : Stmt { }
