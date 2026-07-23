namespace CanDoIt.TestStudio.Core.Abi;

/// <summary>Immutable <see cref="IParameterSymbol"/>.</summary>
public sealed class ParameterSymbol(string type, string name) : IParameterSymbol
{
    /// <inheritdoc />
    public string Name { get; } = name ?? string.Empty;

    /// <inheritdoc />
    public string Type { get; } = type ?? string.Empty;
}

/// <summary>Immutable <see cref="IFunctionSymbol"/>.</summary>
public sealed class FunctionSymbol : IFunctionSymbol
{
    /// <summary>Creates a function symbol. The parameter list is copied, so it cannot change.</summary>
    public FunctionSymbol(
        string name,
        string returnType,
        IReadOnlyList<IParameterSymbol> parameters,
        SourceLocation location)
    {
        Name = name ?? throw new ArgumentNullException(nameof(name));
        ReturnType = returnType ?? string.Empty;
        Parameters = parameters is null ? [] : parameters.ToArray();
        Location = location;
    }

    /// <inheritdoc />
    public string Name { get; }

    /// <inheritdoc />
    public string ReturnType { get; }

    /// <inheritdoc />
    public IReadOnlyList<IParameterSymbol> Parameters { get; }

    /// <inheritdoc />
    public SourceLocation Location { get; }

    /// <inheritdoc />
    public string Signature =>
        $"{ReturnType} {Name}({(Parameters.Count == 0 ? "void" : string.Join(", ", Parameters.Select(Describe)))})";

    private static string Describe(IParameterSymbol p) =>
        string.IsNullOrEmpty(p.Name) ? p.Type : $"{p.Type} {p.Name}";
}

/// <summary>Immutable <see cref="ITranslationUnit"/>.</summary>
public sealed class TranslationUnit : ITranslationUnit
{
    /// <summary>Creates a unit. The function list is copied, so it cannot change.</summary>
    public TranslationUnit(string name, string path, IReadOnlyList<IFunctionSymbol> functions)
    {
        Name = name ?? throw new ArgumentNullException(nameof(name));
        Path = path ?? throw new ArgumentNullException(nameof(path));
        Functions = functions is null ? [] : functions.ToArray();
    }

    /// <inheritdoc />
    public string Name { get; }

    /// <inheritdoc />
    public string Path { get; }

    /// <inheritdoc />
    public IReadOnlyList<IFunctionSymbol> Functions { get; }
}

/// <summary>Immutable <see cref="IAbiSnapshot"/>.</summary>
public sealed class AbiSnapshot : IAbiSnapshot
{
    /// <summary>A snapshot with nothing in it - used when no workspace is open.</summary>
    public static AbiSnapshot Empty { get; } = new([]);

    private readonly Dictionary<string, ITranslationUnit> _byPath;

    /// <summary>Creates a snapshot over a set of units. The list is copied.</summary>
    public AbiSnapshot(IReadOnlyList<ITranslationUnit> translationUnits)
    {
        TranslationUnits = translationUnits is null ? [] : translationUnits.ToArray();

        // Indexed for O(1) lookup by path; the Function Browser resolves a unit on every
        // document activation, so a linear scan over a large workspace would be felt.
        _byPath = new Dictionary<string, ITranslationUnit>(StringComparer.Ordinal);
        foreach (ITranslationUnit unit in TranslationUnits)
        {
            _byPath[Normalise(unit.Path)] = unit;
        }
    }

    /// <inheritdoc />
    public IReadOnlyList<ITranslationUnit> TranslationUnits { get; }

    /// <inheritdoc />
    public int FunctionCount => TranslationUnits.Sum(u => u.Functions.Count);

    /// <inheritdoc />
    public ITranslationUnit? FindTranslationUnit(string path) =>
        string.IsNullOrEmpty(path) ? null
        : _byPath.TryGetValue(Normalise(path), out ITranslationUnit? unit) ? unit
        : null;

    /// <summary>Path identity: separator style and case must not decide a match on Windows.</summary>
    private static string Normalise(string path) => path.Replace('\\', '/').ToLowerInvariant();
}
