namespace CanDoIt.TestStudio.Core.Abi;

/// <summary>Where a symbol appears in source: a file, and a 1-based line and column.</summary>
/// <remarks>
/// Column is optional because not every producer resolves one; 0 means "not known". The engine
/// derives both from byte offsets at the point of reporting, which is where the frontend's design
/// says line information must come from (ADR-017 M4).
/// </remarks>
public readonly record struct SourceLocation(string File, int Line, int Column = 0)
{
    /// <summary>An unknown location, for symbols whose origin could not be determined.</summary>
    public static SourceLocation None { get; } = new(string.Empty, 0);

    /// <summary>Whether this location points at real source.</summary>
    public bool IsKnown => !string.IsNullOrEmpty(File) && Line > 0;
}

/// <summary>One parameter of a function.</summary>
public interface IParameterSymbol
{
    /// <summary>Declared name, or empty when the declaration omits one (<c>int</c>, <c>...</c>).</summary>
    string Name { get; }

    /// <summary>Declared type, as written in source.</summary>
    string Type { get; }
}

/// <summary>A function discovered in a translation unit.</summary>
public interface IFunctionSymbol
{
    /// <summary>The function's name.</summary>
    string Name { get; }

    /// <summary>The declared return type, as written in source.</summary>
    string ReturnType { get; }

    /// <summary>Parameters in declaration order. Empty for <c>void</c> or no parameters.</summary>
    IReadOnlyList<IParameterSymbol> Parameters { get; }

    /// <summary>Where the function is declared or defined.</summary>
    SourceLocation Location { get; }

    /// <summary>A display signature, e.g. <c>int add(int a, int b)</c>.</summary>
    string Signature { get; }
}

/// <summary>One source or header file, and the functions found in it.</summary>
/// <remarks>
/// Namespaces and classes are deliberately absent: the current extraction is C-oriented and
/// cannot report them honestly. They are deferred rather than guessed (Commandment 9).
/// </remarks>
public interface ITranslationUnit
{
    /// <summary>File name, e.g. <c>alpha.c</c>.</summary>
    string Name { get; }

    /// <summary>Full path on disk, original case preserved.</summary>
    string Path { get; }

    /// <summary>Functions found in this unit, in source order.</summary>
    IReadOnlyList<IFunctionSymbol> Functions { get; }
}

/// <summary>
/// An immutable, read-only view of the code in the open workspace.
/// </summary>
/// <remarks>
/// A SNAPSHOT: it never changes once produced. A new one is built when the workspace changes, so
/// a consumer holding an old snapshot keeps a consistent picture rather than seeing it mutate
/// underneath. This is the foundation later milestones (Test Editor, Coverage, Validation) read
/// from; it deliberately exposes structure only, and no behaviour.
/// </remarks>
public interface IAbiSnapshot
{
    /// <summary>Every translation unit in the workspace, in path order.</summary>
    IReadOnlyList<ITranslationUnit> TranslationUnits { get; }

    /// <summary>Total functions across all units.</summary>
    int FunctionCount { get; }

    /// <summary>
    /// Finds the unit for a source path, matching case-insensitively and ignoring separator
    /// style, or null when the path is not part of this snapshot.
    /// </summary>
    ITranslationUnit? FindTranslationUnit(string path);
}
