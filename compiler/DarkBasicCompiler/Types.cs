namespace DarkBasicCompiler;

enum TypeKind { Integer, Float, String, Dword, Boolean, Byte, Word, DoubleFloat, DoubleInteger, Udt }

/// <summary>A DBPro value type: one of the built-in types or a user-defined TYPE.</summary>
sealed record BasicType(TypeKind Kind, string? UdtName = null)
{
    public static readonly BasicType Integer = new(TypeKind.Integer);
    public static readonly BasicType Float = new(TypeKind.Float);
    public static readonly BasicType String = new(TypeKind.String);
    public static readonly BasicType Dword = new(TypeKind.Dword);
    public static readonly BasicType Boolean = new(TypeKind.Boolean);
    public static readonly BasicType Byte = new(TypeKind.Byte);
    public static readonly BasicType Word = new(TypeKind.Word);
    public static readonly BasicType DoubleFloat = new(TypeKind.DoubleFloat);
    public static readonly BasicType DoubleInteger = new(TypeKind.DoubleInteger);

    public static BasicType Udt(string name) => new(TypeKind.Udt, name);

    public bool IsString => Kind == TypeKind.String;
    public bool IsUdt => Kind == TypeKind.Udt;
    public bool IsNumeric => Kind is not (TypeKind.String or TypeKind.Udt);
    public bool IsFloating => Kind is TypeKind.Float or TypeKind.DoubleFloat;
    public bool IsIntegral => IsNumeric && !IsFloating;

    /// <summary>The C++ type of a variable of this type.</summary>
    public string Cpp => Kind switch
    {
        TypeKind.Integer => "int",
        TypeKind.Float => "float",
        TypeKind.String => "std::string",
        TypeKind.Dword => "unsigned int",
        TypeKind.Boolean => "unsigned char",
        TypeKind.Byte => "unsigned char",
        TypeKind.Word => "unsigned short",
        TypeKind.DoubleFloat => "double",
        TypeKind.DoubleInteger => "long long",
        TypeKind.Udt => "T_" + UdtName,
        _ => throw new InvalidOperationException(),
    };

    public override string ToString() => Kind switch
    {
        TypeKind.Udt => UdtName!,
        TypeKind.DoubleFloat => "double float",
        TypeKind.DoubleInteger => "double integer",
        _ => Kind.ToString().ToLowerInvariant(),
    };

    /// <summary>The type named after AS (integer, float, double float, ...), or null.</summary>
    public static BasicType? FromName(string name) => name switch
    {
        "INTEGER" => Integer,
        "FLOAT" => Float,
        "STRING" => String,
        "DWORD" => Dword,
        "BOOLEAN" => Boolean,
        "BYTE" => Byte,
        "WORD" => Word,
        "DOUBLE FLOAT" => DoubleFloat,
        "DOUBLE INTEGER" => DoubleInteger,
        _ => null,
    };

    /// <summary>The type an undeclared name gets from its suffix: # float, $ string, none integer.</summary>
    public static BasicType FromSuffix(string name) =>
        name.EndsWith('#') ? Float : name.EndsWith('$') ? String : Integer;
}
