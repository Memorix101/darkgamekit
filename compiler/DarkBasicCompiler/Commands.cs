using System.Reflection;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace DarkBasicCompiler;

/// <summary>A parameter of a DarkGameKit function, as declared in its header.</summary>
/// IsOutput: the function writes the argument (T&, T* or a char* buffer DBPro marks as a variable).
sealed record CppParam(string CppType, BasicType Type, bool IsOutput, bool HasDefault)
{
    public bool IsPointer => IsOutput && CppType.EndsWith('*');
}

/// <summary>One C++ overload of a DarkGameKit function.</summary>
sealed record CppFunction(string Name, string ReturnCpp, BasicType? Returns, IReadOnlyList<CppParam> Params)
{
    public int MinArgs => Params.Count(p => !p.HasDefault);
    public int MaxArgs => Params.Count;
    public bool ReturnsCharPointer => ReturnCpp.Replace(" ", "") is "char*" or "constchar*";
}

/// <summary>A BASIC command (one name, all its overloads) and the DarkGameKit function behind it.</summary>
sealed class Command
{
    public required string Name { get; init; }            // upper case, words separated by one space
    public required string[] Words { get; init; }
    public List<CommandRow> Rows { get; } = new();         // DBPro's overloads, from commands.json
    public List<CppFunction> Functions { get; } = new();   // DarkGameKit's overloads
    public bool Provided => Functions.Count > 0;
    public bool CanReturn => Rows.Any(r => r.Returns != "");
    public bool CanBeStatement => Rows.Count == 0 || Rows.Any(r => r.Returns == "");
    public override string ToString() => Name;
}

sealed record CommandRow(string Category, string Returns, string Args, string Params, string Gdk, string Dll);

/// <summary>
/// The command table: DBPro's commands (commands.json, embedded) joined with the functions
/// DarkGameKit declares in DarkGameKit_Lib/*.h. A command is translated to the first of these
/// names DarkGameKit declares (case ignored): its DarkGDK function, the DLL function for the
/// physics commands (ODE_Start), or db + the command's words (SPRITE EXIST -> dbSpriteExist).
/// </summary>
sealed class CommandTable
{
    readonly Dictionary<string, Command> commands = new();
    readonly Dictionary<string, List<CppFunction>> functions = new(StringComparer.OrdinalIgnoreCase);

    /// <summary>Commands keyed by their first word, longest names first.</summary>
    readonly Dictionary<string, List<Command>> byFirstWord = new();

    public int Count => commands.Count;
    public IEnumerable<Command> All => commands.Values;

    public static CommandTable Load(string? libraryDir)
    {
        var table = new CommandTable();
        if (libraryDir != null)
            foreach (var header in Directory.GetFiles(libraryDir, "*.h"))
                table.ReadHeader(File.ReadAllText(header));
        table.ReadCommands();
        return table;
    }

    public Command? Find(string name) => commands.GetValueOrDefault(name);

    /// <summary>Commands whose name starts with this word, longest first.</summary>
    public IReadOnlyList<Command> StartingWith(string word) =>
        byFirstWord.TryGetValue(word, out var list) ? list : Array.Empty<Command>();

    public IReadOnlyList<CppFunction> Functions(string name) =>
        functions.TryGetValue(name, out var list) ? list : Array.Empty<CppFunction>();

    // ------------------------------------------------------------------------------------------
    // commands.json
    // ------------------------------------------------------------------------------------------
    void ReadCommands()
    {
        using var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("commands.json")
            ?? throw new InvalidOperationException("commands.json is not embedded");
        using var json = JsonDocument.Parse(stream);
        foreach (var row in json.RootElement.EnumerateArray())
        {
            if (row.GetProperty("keyword").GetBoolean())
                continue; // statements (IF, PRINT, DIM, ...) are the parser's
            string name = Normalize(row.GetProperty("command").GetString()!);
            var r = new CommandRow(row.GetProperty("category").GetString()!, row.GetProperty("returns").GetString()!,
                row.GetProperty("args").GetString()!, row.GetProperty("params").GetString()!,
                row.GetProperty("gdk").GetString()!, row.GetProperty("dll").GetString()!);
            if (r.Category == "Core" && r.Args.Contains('H'))
                continue; // the array commands are translated by the compiler
            if (!commands.TryGetValue(name, out var command))
            {
                command = new Command { Name = name, Words = name.Split(' ') };
                commands[name] = command;
            }
            command.Rows.Add(r);
        }

        foreach (var command in commands.Values)
        {
            foreach (var candidate in CandidateNames(command))
                if (functions.TryGetValue(candidate, out var list))
                {
                    foreach (var f in list)
                        command.Functions.Add(MarkOutputs(command, f));
                    break;
                }
            if (!byFirstWord.TryGetValue(command.Words[0], out var bucket))
                byFirstWord[command.Words[0]] = bucket = new List<Command>();
            bucket.Add(command);
        }
        foreach (var bucket in byFirstWord.Values)
            bucket.Sort((a, b) => b.Words.Length.CompareTo(a.Words.Length));
    }

    /// <summary>A char* parameter is a string variable the function fills when DBPro's command
    /// marks that parameter as a variable (READ STRING 1, a$).</summary>
    static CppFunction MarkOutputs(Command command, CppFunction f)
    {
        if (!f.Params.Any(p => p.CppType == "char*"))
            return f;
        var ps = f.Params.ToList();
        foreach (var row in command.Rows)
        {
            var outputs = new List<bool>();
            foreach (char c in row.Args)
                if (c == '*')
                {
                    if (outputs.Count > 0)
                        outputs[^1] = true;
                }
                else
                    outputs.Add(false);
            if (outputs.Count != ps.Count)
                continue;
            for (int i = 0; i < ps.Count; i++)
                if (outputs[i] && ps[i].CppType == "char*")
                    ps[i] = ps[i] with { IsOutput = true };
        }
        return f with { Params = ps };
    }

    public static string Normalize(string name) => string.Join(' ', name.ToUpperInvariant().Split(' ', StringSplitOptions.RemoveEmptyEntries));

    static IEnumerable<string> CandidateNames(Command command)
    {
        foreach (var row in command.Rows)
        {
            if (row.Gdk != "")
            {
                var m = Regex.Match(row.Gdk, @"(db\w+)\s*\(");
                if (m.Success)
                    yield return m.Groups[1].Value;
            }
            if (row.Category == "Bullet" && row.Dll != "")
                yield return row.Dll;
        }
        yield return "db" + string.Concat(command.Words.Select(w => w.Replace("$", "").Replace("#", "")));
    }

    // ------------------------------------------------------------------------------------------
    // DarkGameKit headers
    // ------------------------------------------------------------------------------------------
    static readonly Regex Declaration = new(
        @"(?<![\w:])(?:inline\s+|static\s+)*(?<ret>(?:const\s+)?(?:unsigned\s+)?(?:long\s+long|[A-Za-z_][\w:]*)(?:\s*[\*&])*)\s+(?<name>db\w+|ODE_\w+|BPhys_\w+)\s*\((?<params>[^()]*)\)\s*(?:const\s*)?(?:;|\{)",
        RegexOptions.Compiled);

    void ReadHeader(string text)
    {
        text = Regex.Replace(text, @"//[^\n]*|/\*.*?\*/", "", RegexOptions.Singleline);
        foreach (Match m in Declaration.Matches(text))
        {
            string ret = Squash(m.Groups["ret"].Value);
            if (ret is "return" or "else" or "new" or "delete")
                continue;
            BasicType? returns = null;
            if (ret != "void")
            {
                var rt = FromCpp(ret, out bool retOutput, out bool retOk);
                returns = retOk && !retOutput ? rt : null;
            }
            if (ret != "void" && returns == null)
                continue; // returns something BASIC cannot hold
            var ps = new List<CppParam>();
            bool usable = true;
            string paramText = m.Groups["params"].Value.Trim();
            if (paramText is not ("" or "void"))
                foreach (var raw in paramText.Split(','))
                {
                    string p = raw.Trim();
                    bool hasDefault = p.Contains('=');
                    if (hasDefault)
                        p = p[..p.IndexOf('=')].Trim();
                    // drop the parameter name
                    var pm = Regex.Match(p, @"^(?<type>.*?[\*&\s])\s*(?<name>[A-Za-z_]\w*)$");
                    string type = Squash(pm.Success ? pm.Groups["type"].Value : p);
                    var bt = FromCpp(type, out bool output, out bool ok);
                    if (!ok) { usable = false; break; }
                    ps.Add(new CppParam(type, bt, output, hasDefault));
                }
            if (!usable)
                continue;
            var f = new CppFunction(m.Groups["name"].Value, ret, returns, ps);
            if (!functions.TryGetValue(f.Name, out var list))
                functions[f.Name] = list = new List<CppFunction>();
            if (!list.Any(o => o.Params.Select(p => p.CppType).SequenceEqual(f.Params.Select(p => p.CppType))))
                list.Add(f);
        }
    }

    static string Squash(string type) => Regex.Replace(Regex.Replace(type.Trim(), @"\s+", " "), @"\s*([\*&])", "$1");

    /// <summary>The BASIC type a C++ parameter or return type carries.</summary>
    static BasicType FromCpp(string type, out bool output, out bool ok)
    {
        output = false;
        ok = true;
        switch (type)
        {
            case "int": case "long": case "signed int": return BasicType.Integer;
            case "unsigned int": case "DWORD": case "unsigned long": case "uintptr_t": return BasicType.Dword;
            case "bool": return BasicType.Boolean;
            case "float": case "btScalar": return BasicType.Float;
            case "double": return BasicType.DoubleFloat;
            case "long long": case "int64_t": return BasicType.DoubleInteger;
            case "unsigned char": return BasicType.Byte;
            case "unsigned short": return BasicType.Word;
            case "char*": case "const char*": case "const std::string&": case "std::string": return BasicType.String;
            case "std::string&": case "std::string*": output = true; return BasicType.String;
            case "int&": output = true; return BasicType.Integer;
            case "float&": output = true; return BasicType.Float;
            case "double&": output = true; return BasicType.DoubleFloat;
            case "unsigned int&": case "DWORD&": output = true; return BasicType.Dword;
            case "int*": output = true; return BasicType.Integer;
            case "float*": output = true; return BasicType.Float;
            case "double*": output = true; return BasicType.DoubleFloat;
            case "unsigned char*": output = true; return BasicType.Byte;
            case "unsigned short*": output = true; return BasicType.Word;
            case "unsigned int*": case "DWORD*": output = true; return BasicType.Dword;
            case "long long*": output = true; return BasicType.DoubleInteger;
            default: ok = false; return BasicType.Integer;
        }
    }
}
