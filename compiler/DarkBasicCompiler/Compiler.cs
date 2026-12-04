using System.Text;

namespace DarkBasicCompiler;

/// <summary>
/// Runs the stages: read the files (with #include), replace #constant names, parse, bind
/// (names, types, commands) and write C++.
/// </summary>
sealed class Compiler
{
    readonly CommandTable commands;
    readonly Diagnostics diag;

    /// <summary>
    /// Source files whose text comes from another file (full path -> that file): an editor's
    /// unsaved changes (dgkc --unsaved). Messages still name the source file.
    /// </summary>
    public Dictionary<string, string> Unsaved { get; } = new(StringComparer.OrdinalIgnoreCase);

    public Compiler(CommandTable commands, Diagnostics diag)
    {
        this.commands = commands;
        this.diag = diag;
    }

    /// <param name="debugger">write the hooks of the IDE's debugger</param>
    public string? Compile(DbproProject project, bool debugger = false)
    {
        var files = new List<(string File, List<Token> Tokens)>();
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        Load(project.MainFile, files, seen);
        foreach (var include in project.Includes)
            Load(include, files, seen);
        if (files.Count == 0)
            return null;

        var constants = new Dictionary<string, List<Token>>();
        foreach (var f in files)
            CollectConstants(f.Tokens, constants);
        for (int i = 0; i < files.Count; i++)
            files[i] = (files[i].File, ReplaceConstants(files[i].Tokens, constants));

        var program = new Program();
        Parser.Parse(files[0].Tokens, commands, diag, program, program.Main);
        // included files follow the main program, after its implicit END: their functions
        // are called, their labels reached by GOTO and GOSUB
        if (files.Count > 1)
            program.Main.Add(new EndStmt { At = new Location(files[0].File, int.MaxValue, 1), Implicit = true });
        foreach (var f in files.Skip(1))
            Parser.Parse(f.Tokens, commands, diag, program, program.Main);
        if (diag.Errors > 0)
            return null;

        var binder = new Binder(commands, diag);
        binder.Bind(program);
        if (diag.Errors > 0)
            return null;
        return new CppWriter(program, binder, project, debugger).Write();
    }

    /// <summary>Tokenizes a file and, in order, the files it includes (each file once).</summary>
    void Load(string path, List<(string, List<Token>)> files, HashSet<string> seen)
    {
        string full = Path.GetFullPath(path);
        if (!seen.Add(full))
            return;
        string text;
        try
        {
            text = File.ReadAllText(Unsaved.TryGetValue(full, out var content) ? content : full, Encoding.Latin1);
        }
        catch (IOException e)
        {
            diag.Error(new Location(path, 1, 1), e.Message);
            return;
        }
        var tokens = Lexer.Tokenize(text, full, diag);
        var includes = new List<string>();
        var kept = new List<Token>();
        for (int i = 0; i < tokens.Count; i++)
        {
            if (tokens[i].Kind == TokenKind.Word && tokens[i].Text == "#INCLUDE")
            {
                if (i + 1 < tokens.Count && tokens[i + 1].Kind == TokenKind.String)
                {
                    string name = tokens[i + 1].Text;
                    string candidate = Path.Combine(Path.GetDirectoryName(full)!, name);
                    if (File.Exists(candidate))
                        includes.Add(candidate);
                    else
                        diag.Error(tokens[i].At, $"#include file {name} not found");
                    i++;
                }
                else
                    diag.Error(tokens[i].At, "#include needs a file name in quotes");
                continue;
            }
            kept.Add(tokens[i]);
        }
        files.Add((full, kept));
        foreach (var include in includes)
            Load(include, files, seen);
    }

    /// <summary>#constant name value (or name = value): the rest of the line replaces the name.</summary>
    void CollectConstants(List<Token> tokens, Dictionary<string, List<Token>> constants)
    {
        for (int i = 0; i < tokens.Count; i++)
        {
            if (!(tokens[i].Kind == TokenKind.Word && tokens[i].Text == "#CONSTANT"))
                continue;
            var at = tokens[i].At;
            int j = i + 1;
            if (j >= tokens.Count || tokens[j].Kind != TokenKind.Word)
            {
                diag.Error(at, "#constant needs a name");
                continue;
            }
            string name = tokens[j++].Text;
            if (j < tokens.Count && tokens[j].Is("="))
                j++;
            var value = new List<Token>();
            while (j < tokens.Count && tokens[j].Kind is not (TokenKind.NewLine or TokenKind.End or TokenKind.Colon))
                value.Add(tokens[j++]);
            if (value.Count == 0)
                diag.Error(at, $"#constant {name} has no value");
            else if (constants.ContainsKey(name))
                diag.Warning(at, $"#constant {name} is declared again; the first value is used");
            else
                constants[name] = value;
            // drop the line
            tokens.RemoveRange(i, j - i);
            i--;
        }
    }

    static List<Token> ReplaceConstants(List<Token> tokens, Dictionary<string, List<Token>> constants)
    {
        if (constants.Count == 0)
            return tokens;
        var output = new List<Token>(tokens.Count);
        foreach (var tok in tokens)
            Expand(tok, constants, output, 0);
        return output;
    }

    static void Expand(Token tok, Dictionary<string, List<Token>> constants, List<Token> output, int depth)
    {
        // the value replaces the name as text, without brackets (#constant N 1+2: N*3 is 1+2*3)
        if (tok.Kind == TokenKind.Word && depth < 16 && constants.TryGetValue(tok.Text, out var value))
        {
            foreach (var v in value)
                Expand(v with { At = tok.At }, constants, output, depth + 1);
            return;
        }
        output.Add(tok);
    }
}
