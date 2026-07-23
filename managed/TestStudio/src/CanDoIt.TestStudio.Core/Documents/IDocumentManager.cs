namespace CanDoIt.TestStudio.Core.Documents;

/// <summary>Identifies a document in an event.</summary>
public sealed class DocumentEventArgs(DocumentKey key) : EventArgs
{
    /// <summary>The document the event concerns.</summary>
    public DocumentKey Key { get; } = key;
}

/// <summary>
/// Owns the set of open documents and every policy that governs them.
/// </summary>
/// <remarks>
/// <para>
/// THIS TYPE OWNS POLICY; THE DOCKING HOST OWNS TRANSLATION. Identity, reuse, preview eviction,
/// promotion and close ordering are decided here, in a type with no WPF dependency, so all of it
/// is unit-testable. The docking host merely reflects the resulting events into AvalonDock and
/// decides nothing. If that split blurs, document behaviour stops being testable and the docking
/// library becomes impossible to replace.
/// </para>
/// <para>
/// The manager never opens documents on its own initiative. Callers are expected to come through
/// the navigation service, which is what keeps the four navigation paths from diverging.
/// </para>
/// </remarks>
public interface IDocumentManager
{
    /// <summary>Open documents, in tab order. A snapshot - safe to enumerate while handling events.</summary>
    IReadOnlyList<DocumentEntry> Documents { get; }

    /// <summary>The focused document, or null when none is open.</summary>
    DocumentEntry? Active { get; }

    /// <summary>
    /// Opens <paramref name="key"/>, or activates it if already open.
    /// </summary>
    /// <remarks>
    /// Never produces a duplicate. Opening an existing PREVIEW as <see cref="OpenMode.Pinned"/>
    /// promotes it in place rather than opening a second copy. Opening as
    /// <see cref="OpenMode.Preview"/> evicts whatever currently occupies the preview slot.
    /// </remarks>
    DocumentEntry Open(DocumentKey key, OpenMode mode);

    /// <summary>Focuses an already-open document. No-op if it is not open.</summary>
    void Activate(DocumentKey key);

    /// <summary>
    /// Promotes a preview to pinned. Idempotent; no-op if already pinned or not open.
    /// </summary>
    /// <remarks>
    /// MUST be called BEFORE an edit is applied (Stage 8.2 E1). Promoting afterwards leaves a
    /// window in which a dirty preview can be evicted by the next preview and its changes lost.
    /// </remarks>
    void NotifyEdited(DocumentKey key);

    /// <summary>
    /// Closes one document.
    /// </summary>
    /// <returns>
    /// True if it closed; false if it was not open, or the close guard declined.
    /// </returns>
    bool Close(DocumentKey key);

    /// <summary>
    /// Closes several documents as ONE operation.
    /// </summary>
    /// <returns>True if all closed; false if the guard declined, in which case NOTHING closed.</returns>
    /// <remarks>
    /// All-or-nothing, and the guard is consulted once for every dirty document among them. This
    /// is what makes closing a project a single prompt rather than one per editor.
    /// </remarks>
    bool CloseMany(IEnumerable<DocumentKey> keys);

    /// <summary>Raised after a document is created and added.</summary>
    event EventHandler<DocumentEventArgs>? Opened;

    /// <summary>Raised after a document is removed and disposed.</summary>
    event EventHandler<DocumentEventArgs>? Closed;

    /// <summary>Raised after the focused document changes.</summary>
    event EventHandler<DocumentEventArgs>? Activated;

    /// <summary>Raised after a document's <see cref="OpenMode"/> changes.</summary>
    event EventHandler<DocumentEventArgs>? ModeChanged;
}
