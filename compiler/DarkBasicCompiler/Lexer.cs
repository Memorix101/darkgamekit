using System.Globalization;
using System.Text;

namespace DarkBasicCompiler;

enum TokenKind
{
    Word,       // a name or keyword, with its # or $ suffix (upper case in Text)
    Integer,
    Float,
    String,
    Operator,   // + - * / ^ = <> < > <= >= && || ~~ .. << >> ( ) , ; . [ ]
    Colon,
    NewLine,
    End,
}

sealed record Token(TokenKind Kind, string Text, Location At, long IntValue = 0, double FloatValue = 0, bool SpaceBefore = false)
{
    public bool Is(string text) => (Kind is TokenKind.Word or TokenKind.Operator) && Text == text;
    public override string ToString() => Kind switch
    {
        TokenKind.NewLine => "end of line",
        TokenKind.End => "end of file",
        TokenKind.String => "\"" + Text + "\"",
        _ => Text,
    };
}

/// <summary>
/// Splits DBPro source into tokens. Words are upper-cased (DBPro is case-insensitive);
/// remarks (REM, ', `, //, REMSTART..REMEND) are dropped; line breaks are kept because they
/// end statements. Hex, binary and octal literals keep their prefix in Text: they are dwords.
/// </summary>
sealed class Lexer
{
    readonly string src;
    readonly string file;
    readonly Diagnostics diag;
    int pos, line = 1, lineStart;
    readonly List<Token> tokens = new();

    Lexer(string src, string file, Diagnostics diag)
    {
        this.src = src;
        this.file = file;
        this.diag = diag;
    }

    public static List<Token> Tokenize(string src, string file, Diagnostics diag)
    {
        var lexer = new Lexer(src, file, diag);
        lexer.Run();
        return lexer.tokens;
    }

    Location Here => new(file, line, pos - lineStart + 1);
    char Peek(int ahead = 0) => pos + ahead < src.Length ? src[pos + ahead] : '\0';

    static bool IsWordStart(char c) => char.IsAsciiLetter(c) || c == '_';
    static bool IsWordChar(char c) => char.IsAsciiLetterOrDigit(c) || c == '_';

    void NewLine()
    {
        line++;
        lineStart = pos;
    }

    void Add(TokenKind kind, string text, Location at, bool space, long i = 0, double f = 0) =>
        tokens.Add(new Token(kind, text, at, i, f, space));

    void Run()
    {
        bool space = false;
        while (pos < src.Length)
        {
            char c = src[pos];
            var at = Here;
            if (c == '\n')
            {
                pos++;
                Add(TokenKind.NewLine, "\n", at, space);
                NewLine();
                space = false;
                continue;
            }
            if (c is ' ' or '\t' or '\r' or '\f' or '\v' || c == '\u001a')
            {
                pos++;
                space = true;
                continue;
            }
            if (c is '`' or '\'' || (c == '/' && Peek(1) == '/'))
            {
                SkipLine();
                continue;
            }
            if (c == '!' && src.AsSpan(lineStart, pos - lineStart).Trim().Length == 0)
            {
                // a debugger breakpoint: the line runs as if the ! were not there
                pos++;
                space = true;
                continue;
            }
            if (c == ';' && !LineMentionsPrintOrInput())
            {
                // outside PRINT and INPUT lines a semicolon separates statements, like ':'
                pos++;
                Add(TokenKind.Colon, ";", at, true);
                space = false;
                continue;
            }
            if (IsWordStart(c))
            {
                int start = pos;
                while (IsWordChar(Peek()))
                    pos++;
                if (Peek() is '#' or '$')
                    pos++;
                string word = src[start..pos].ToUpperInvariant();
                if (word is "REM" or "HIDESTART" or "HIDEEND")
                {
                    SkipLine();
                    continue;
                }
                if (word == "REMSTART")
                {
                    SkipRemBlock();
                    space = true;
                    continue;
                }
                Add(TokenKind.Word, word, at, space);
                space = false;
                continue;
            }
            if (c == '#' && IsWordStart(Peek(1)))
            {
                // #include, #constant
                int start = pos++;
                while (IsWordChar(Peek()))
                    pos++;
                Add(TokenKind.Word, src[start..pos].ToUpperInvariant(), at, space);
                space = false;
                continue;
            }
            if (char.IsAsciiDigit(c) && DigitWordAt() is { } digitWord)
            {
                // command words that start with a digit (LOAD 3DSOUND, 3DS2X)
                pos += digitWord.Length;
                Add(TokenKind.Word, digitWord, at, space);
                space = false;
                continue;
            }
            if (char.IsAsciiDigit(c) || (c == '.' && char.IsAsciiDigit(Peek(1))))
            {
                LexNumber(at, space);
                space = false;
                continue;
            }
            if (c == '%' && Peek(1) is '0' or '1')
            {
                // binary literal %1011
                int start = pos++;
                long v = 0;
                while (Peek() is '0' or '1')
                    v = v * 2 + (src[pos++] - '0');
                Add(TokenKind.Integer, src[start..pos], at, space, v);
                space = false;
                continue;
            }
            if (c == '"')
            {
                pos++;
                var sb = new StringBuilder();
                while (pos < src.Length && src[pos] != '"' && src[pos] != '\n')
                    sb.Append(src[pos++]);
                if (Peek() == '"')
                    pos++;
                else
                    diag.Error(at, "string is not closed");
                Add(TokenKind.String, sb.ToString(), at, space);
                space = false;
                continue;
            }
            if (c == ':')
            {
                pos++;
                Add(TokenKind.Colon, ":", at, space);
                space = false;
                continue;
            }
            string two = pos + 1 < src.Length ? src.Substring(pos, 2) : "";
            if (two is "<>" or "<=" or ">=" or "=<" or "=>" or "><" or "&&" or "||" or "~~" or ".." or "<<" or ">>" or "%%")
            {
                pos += 2;
                string op = two switch { "=<" => "<=", "=>" => ">=", "><" => "<>", _ => two };
                Add(TokenKind.Operator, op, at, space);
                space = false;
                continue;
            }
            if ("+-*/^=<>(),;.[]".Contains(c))
            {
                pos++;
                Add(TokenKind.Operator, c.ToString(), at, space);
                space = false;
                continue;
            }
            diag.Error(at, $"unexpected character '{c}'");
            pos++;
        }
        tokens.Add(new Token(TokenKind.NewLine, "\n", Here));
        tokens.Add(new Token(TokenKind.End, "", Here));
    }

    static readonly string[] DigitWords = { "3DSOUND", "3DS2X" };

    /// <summary>A command word starting with a digit at pos, when it is a whole word there.</summary>
    string? DigitWordAt()
    {
        foreach (string w in DigitWords)
            if (pos + w.Length <= src.Length
                && string.Compare(src, pos, w, 0, w.Length, StringComparison.OrdinalIgnoreCase) == 0
                && !IsWordChar(Peek(w.Length)))
                return w;
        return null;
    }

    /// <summary>DBPro keeps ';' when "print" or "input" appears earlier on the line (a plain substring test).</summary>
    bool LineMentionsPrintOrInput()
    {
        string before = src[lineStart..pos];
        return before.Contains("print", StringComparison.OrdinalIgnoreCase) || before.Contains("input", StringComparison.OrdinalIgnoreCase);
    }

    void SkipLine()
    {
        while (pos < src.Length && src[pos] != '\n')
            pos++;
    }

    /// <summary>REMSTART ... REMEND (REMEND is a word of its own, anywhere on a line).</summary>
    void SkipRemBlock()
    {
        var at = Here;
        while (pos < src.Length)
        {
            if (IsWordStart(src[pos]) && (pos == 0 || !IsWordChar(src[pos - 1])))
            {
                int start = pos;
                while (IsWordChar(Peek()))
                    pos++;
                if (src[start..pos].Equals("REMEND", StringComparison.OrdinalIgnoreCase))
                    return;
                continue;
            }
            if (src[pos++] == '\n')
                NewLine();
        }
        diag.Error(at, "REMSTART without REMEND");
    }

    void LexNumber(Location at, bool space)
    {
        int start = pos;
        if (src[pos] == '0' && Peek(1) is 'x' or 'X')
        {
            pos += 2;
            while (char.IsAsciiHexDigit(Peek()))
                pos++;
            Add(TokenKind.Integer, src[start..pos], at, space,
                (long)ulong.Parse(src[(start + 2)..pos] is var h && h != "" ? h : "0", NumberStyles.HexNumber));
            return;
        }
        if (src[pos] == '0' && Peek(1) is 'c' or 'C' && Peek(2) is >= '0' and <= '7')
        {
            pos += 2;
            long v = 0;
            while (Peek() is >= '0' and <= '7')
                v = v * 8 + (src[pos++] - '0');
            Add(TokenKind.Integer, src[start..pos], at, space, v);
            return;
        }
        while (char.IsAsciiDigit(Peek()))
            pos++;
        bool isFloat = false;
        if (Peek() == '.' && Peek(1) != '.')
        {
            isFloat = true;
            pos++;
            while (char.IsAsciiDigit(Peek()))
                pos++;
        }
        if (Peek() is 'e' or 'E' && (char.IsAsciiDigit(Peek(1)) || (Peek(1) is '+' or '-' && char.IsAsciiDigit(Peek(2)))))
        {
            isFloat = true;
            pos += 2;
            while (char.IsAsciiDigit(Peek()))
                pos++;
        }
        string text = src[start..pos];
        if (isFloat)
            Add(TokenKind.Float, text, at, space, 0, double.Parse(text, CultureInfo.InvariantCulture));
        else
            Add(TokenKind.Integer, text, at, space, long.TryParse(text, out long v) ? v : long.MaxValue);
    }
}
