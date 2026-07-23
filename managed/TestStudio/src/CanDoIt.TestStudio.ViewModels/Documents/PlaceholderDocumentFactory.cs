using CanDoIt.TestStudio.Core.Documents;

namespace CanDoIt.TestStudio.ViewModels.Documents;

/// <summary>
/// Creates <see cref="PlaceholderDocumentViewModel"/>s for document kinds no feature owns yet.
/// </summary>
/// <remarks>
/// Registered LAST among the document factories. Because the manager asks each factory in turn
/// and takes the first that accepts a kind, a real feature factory registered for the same kind
/// wins; this fallback is consulted only while the kind is unimplemented. That ordering is what
/// lets navigation target Project Overview, Source and Test Editor today and have them quietly
/// upgrade to real editors as those features land - no call site changes.
/// </remarks>
public sealed class PlaceholderDocumentFactory : IDocumentFactory
{
    private static readonly DocumentKind[] Owned =
    [
        DocumentKind.ProjectOverview,
        DocumentKind.TestEditor,
        // FunctionSource is owned by SourceDocumentFactory (M3): source files open as real text,
        // not placeholders.
    ];

    /// <inheritdoc />
    public bool CanCreate(DocumentKind kind) => Array.IndexOf(Owned, kind) >= 0;

    /// <inheritdoc />
    public IDocument Create(DocumentKey key) => CanCreate(key.Kind)
        ? new PlaceholderDocumentViewModel(key)
        : throw new ArgumentOutOfRangeException(
            nameof(key), key.Kind, "This factory does not create that kind.");
}
