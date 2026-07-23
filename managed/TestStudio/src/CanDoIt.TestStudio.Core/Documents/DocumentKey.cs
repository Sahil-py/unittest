namespace CanDoIt.TestStudio.Core.Documents;

/// <summary>The kinds of document the centre well can host (Stage 8.1 §3.2).</summary>
/// <remarks>
/// A closed enum rather than an open string: the composition validator checks that every
/// registered factory targets a known kind, and a typo in a string would silently produce a
/// document nobody can open.
/// </remarks>
public enum DocumentKind
{
    Welcome,
    ProjectOverview,
    TestEditor,
    FunctionSource,
    GeneratedHarness,
    GeneratedStub,
    GeneratedDriver,
    Diff,
    ExecutionSummary,
    RunHistory,
    CoverageReport,
    Documentation,
}

/// <summary>
/// The identity of one document. Value equality; two keys that compare equal refer to the same
/// document and must never produce two tabs.
/// </summary>
/// <remarks>
/// <para>
/// THE TRIPLE IS DELIBERATE (Stage 8.2 D3). <see cref="ViewIndex"/> is always 0 in V1 and exists
/// so that document splitting - opening the SAME subject in a second view - can be added later
/// without changing identity. Identity is persisted (pinned documents survive restart), so
/// adding a field afterwards would invalidate every stored key in the field. It costs one int
/// today and would cost a migration later.
/// </para>
/// <para>
/// POSITION IS NOT IDENTITY (Stage 8.2 E5). Navigating to the same file at a different line
/// activates the existing document and scrolls it; it never opens a second one. Line numbers,
/// carets and scroll offsets travel with the navigation request, not with the key.
/// </para>
/// </remarks>
/// <param name="Kind">Which kind of document.</param>
/// <param name="SubjectKey">
/// What the document is about, in a form stable across sessions: a file path, a
/// <c>unit::function</c> pair, a run id. Compared with ordinal equality, so casing matters -
/// producers must normalise before constructing a key.
/// </param>
/// <param name="ViewIndex">Which view of the subject. Always 0 until splitting exists.</param>
public readonly record struct DocumentKey(DocumentKind Kind, string SubjectKey, int ViewIndex = 0)
{
    /// <summary>Separator between a unit and a function in a composite subject key.</summary>
    private const string Separator = "::";

    /// <summary>The Welcome document. Singleton - one subject, one view.</summary>
    public static DocumentKey Welcome { get; } = new(DocumentKind.Welcome, string.Empty);

    /// <summary>The overview of one project, identified by its path.</summary>
    public static DocumentKey ProjectOverview(string projectPath) =>
        new(DocumentKind.ProjectOverview, Normalise(projectPath));

    /// <summary>The test editor for one function. One editor per function, never per test case.</summary>
    public static DocumentKey TestEditor(string unitPath, string functionName) =>
        new(DocumentKind.TestEditor, Normalise(unitPath) + Separator + functionName);

    /// <summary>The read-only source of one file.</summary>
    public static DocumentKey FunctionSource(string sourcePath) =>
        new(DocumentKind.FunctionSource, Normalise(sourcePath));

    /// <summary>Generated code for one unit.</summary>
    public static DocumentKey Generated(DocumentKind kind, string unitPath)
    {
        if (kind is not (DocumentKind.GeneratedHarness or DocumentKind.GeneratedStub
            or DocumentKind.GeneratedDriver))
        {
            throw new ArgumentOutOfRangeException(nameof(kind), kind, "Not a generated-code kind.");
        }

        return new DocumentKey(kind, Normalise(unitPath));
    }

    /// <summary>
    /// Normalises a path so that keys differing only in separator or casing compare equal.
    /// </summary>
    /// <remarks>
    /// Without this, "src/a.c" and "src\a.c" would open two tabs for one file - the classic
    /// duplicate-document bug on Windows.
    /// </remarks>
    private static string Normalise(string path) =>
        string.IsNullOrEmpty(path) ? string.Empty : path.Replace('\\', '/').ToLowerInvariant();

    /// <inheritdoc />
    public override string ToString() =>
        ViewIndex == 0 ? $"{Kind}({SubjectKey})" : $"{Kind}({SubjectKey})#{ViewIndex}";
}
