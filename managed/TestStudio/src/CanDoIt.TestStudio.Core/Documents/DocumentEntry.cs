namespace CanDoIt.TestStudio.Core.Documents;

/// <summary>A document together with the placement state the manager owns for it.</summary>
/// <remarks>
/// Immutable: the manager replaces an entry rather than mutating one. That keeps every observer
/// reading a consistent snapshot and removes a whole class of "the mode changed while I was
/// reading it" bug. The document instance inside is stable; only the placement changes.
/// </remarks>
/// <param name="Document">The document itself.</param>
/// <param name="Mode">Whether it is previewed or pinned.</param>
/// <param name="IsActive">Whether it is the focused document.</param>
public readonly record struct DocumentEntry(IDocument Document, OpenMode Mode, bool IsActive)
{
    /// <summary>Convenience accessor for the document's identity.</summary>
    public DocumentKey Key => Document.Key;
}
