namespace DarkBasicCompiler;

// ----------------------------------------------------------------------------------------------
// Expressions. The parser builds them; the binder fills in Type (and resolves Name/Call nodes).
// ----------------------------------------------------------------------------------------------
abstract class Expr
{
    public required Location At { get; init; }
    public BasicType Type { get; set; } = BasicType.Integer;
}

sealed class IntLiteral : Expr { public long Value; public int Radix = 10; } // hex, binary and octal literals are dwords
sealed class FloatLiteral : Expr { public double Value; public string Text = ""; }
sealed class StringLiteral : Expr { public string Value = ""; }

/// <summary>A name without brackets: a variable, a constant, or a command without parameters.</summary>
sealed class NameExpr : Expr
{
    public required string Name;          // upper case, with suffix
    public Variable? Variable;            // set by the binder
}

/// <summary>name(args): an array element, a user function call, or a command with brackets.</summary>
sealed class CallExpr : Expr
{
    public required string Name;
    public required List<Expr> Args;
    public Variable? Array;                // set by the binder when it is an array element
    public FunctionDecl? Function;         // ... a user function
    public bool EmptyBrackets;             // name() - for arrays the current list element
}

/// <summary>A DarkGameKit command used as a value (OBJECT POSITION X(1), SCREEN WIDTH()).</summary>
sealed class CommandExpr : Expr
{
    public required Command Command;
    public required List<Expr> Args;
    public CppFunction? Function;          // the overload, set by the binder
}

sealed class FieldExpr : Expr
{
    public required Expr Target;
    public required string Field;
}

sealed class UnaryExpr : Expr
{
    public required string Op;             // - NOT ..
    public required Expr Operand;
}

sealed class BinaryExpr : Expr
{
    public required string Op;
    public required Expr Left;
    public required Expr Right;
}

/// <summary>*address: the value of the variable's type stored at that memory address.</summary>
sealed class DerefExpr : Expr
{
    public required Expr Address;
}

/// <summary>An array command used as a value (ARRAY COUNT(a()), ARRAY INDEX VALID(a())).</summary>
sealed class ArrayFunctionExpr : Expr
{
    public required string Function;
    public required Expr Array;
}

// ----------------------------------------------------------------------------------------------
// Statements
// ----------------------------------------------------------------------------------------------
abstract class Stmt
{
    public required Location At { get; init; }
}

sealed class AssignStmt : Stmt { public required Expr Target; public required Expr Value; }
sealed class CommandStmt : Stmt { public required Command Command; public required List<Expr> Args; public CppFunction? Function; }
sealed class CallStmt : Stmt { public required CallExpr Call; }

sealed class IfStmt : Stmt
{
    public required Expr Condition;
    public required List<Stmt> Then;
    public List<Stmt>? Else;
}

sealed class ForStmt : Stmt
{
    public required Expr Variable;
    public required Expr From;
    public required Expr To;
    public Expr? Step;
    public required List<Stmt> Body;
}

sealed class WhileStmt : Stmt { public required Expr Condition; public required List<Stmt> Body; }
sealed class RepeatStmt : Stmt { public required List<Stmt> Body; public required Expr Condition; }
sealed class DoStmt : Stmt { public required List<Stmt> Body; }
sealed class ExitStmt : Stmt { }

sealed class SelectStmt : Stmt
{
    public required Expr Value;
    public List<CaseClause> Cases { get; } = new();
    public List<Stmt>? Default;
}

sealed class CaseClause
{
    public required Location At;
    public required List<Expr> Values;
    public required List<Stmt> Body;
}

sealed class LabelStmt : Stmt { public required string Name; }
sealed class GotoStmt : Stmt { public required string Label; }
sealed class GosubStmt : Stmt { public required string Label; }
sealed class ReturnStmt : Stmt { }
sealed class EndStmt : Stmt { public bool Implicit; }
sealed class ExitFunctionStmt : Stmt { public Expr? Value; }

/// <summary>DIM name(sizes) [AS type], or a declaration: [GLOBAL|LOCAL] name [AS type].</summary>
sealed class DimStmt : Stmt
{
    public required string Name;
    public required List<Expr> Sizes;
    public BasicType? DeclaredType;
    public Scope Scope;
    public Variable? Variable;
    public bool Ignored;                  // a DIM of another type: DBPro keeps the old array
}

sealed class UndimStmt : Stmt { public required string Name; public Variable? Variable; }

enum Scope { Default, Global, Local }

sealed class DeclareStmt : Stmt
{
    public required string Name;
    public BasicType? DeclaredType;
    public Scope Scope;
    public Expr? Initial;
    public Variable? Variable;
}

sealed class DataStmt : Stmt { public required List<Expr> Values; }
sealed class ReadStmt : Stmt { public required List<Expr> Targets; }
sealed class RestoreStmt : Stmt { public string? Label; }
sealed class IncStmt : Stmt { public required Expr Target; public Expr? Amount; public bool Decrement; }

sealed class PrintStmt : Stmt
{
    public required List<Expr> Items;
    public bool NoNewLine;
}

sealed class InputStmt : Stmt { public Expr? Prompt; public required Expr Target; }

/// <summary>An array command used as a statement (ARRAY INSERT AT BOTTOM a(), EMPTY ARRAY a()).</summary>
sealed class ArrayCommandStmt : Stmt
{
    public required string Command;
    public required Expr Array;
    public Expr? Argument;
}

/// <summary>A statement this compiler parses but drops (with a warning).</summary>
sealed class NopStmt : Stmt { }

// ----------------------------------------------------------------------------------------------
// Declarations
// ----------------------------------------------------------------------------------------------
sealed class TypeDecl
{
    public required Location At;
    public required string Name;
    public List<FieldDecl> Fields { get; } = new();
}

sealed record FieldDecl(Location At, string Name, BasicType Type);

sealed class ParamDecl
{
    public required Location At;
    public required string Name;
    public required BasicType Type;
    public bool IsArray;
    public Variable? Variable;
}

sealed class FunctionDecl
{
    public required Location At;
    public required string Name;
    public List<ParamDecl> Params { get; } = new();
    public List<Stmt> Body { get; } = new();
    public Expr? ReturnValue;                 // the expression after ENDFUNCTION
    public BasicType? ReturnType;             // set by the binder (null: returns nothing)
    public Dictionary<string, Variable> Locals { get; } = new();
    public string CppName => "F_" + Mangle.Name(Name);
}

sealed class Program
{
    public List<Stmt> Main { get; } = new();
    public List<FunctionDecl> Functions { get; } = new();
    public List<TypeDecl> Types { get; } = new();
}

static class Mangle
{
    /// <summary>A C++ identifier for a BASIC name: lower case, the suffixes # and $ become _F and _S
    /// (upper case, so a$ and a_s stay apart).</summary>
    public static string Name(string name) =>
        name.ToLowerInvariant().Replace("#", "_F").Replace("$", "_S");
}
