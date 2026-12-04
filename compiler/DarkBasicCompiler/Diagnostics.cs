namespace DarkBasicCompiler;

/// <summary>A position in a source file (1-based line and column).</summary>
readonly record struct Location(string File, int Line, int Column)
{
    public override string ToString() => $"{File}({Line},{Column})";
}

sealed class CompileError : Exception
{
    public Location Location { get; }
    public CompileError(Location location, string message) : base(message) => Location = location;
}

/// <summary>Errors and warnings, printed like a C compiler's: file(line,col): error: text.</summary>
sealed class Diagnostics
{
    readonly List<string> messages = new();
    public int Errors { get; private set; }
    public int Warnings { get; private set; }
    public IReadOnlyList<string> Messages => messages;

    public void Error(Location at, string text)
    {
        Errors++;
        messages.Add($"{at}: error: {text}");
    }

    public void Warning(Location at, string text)
    {
        Warnings++;
        messages.Add($"{at}: warning: {text}");
    }

    public void Print(TextWriter output)
    {
        foreach (var m in messages)
            output.WriteLine(m);
    }
}
