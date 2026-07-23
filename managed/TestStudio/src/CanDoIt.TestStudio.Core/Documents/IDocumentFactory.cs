namespace CanDoIt.TestStudio.Core.Documents;

/// <summary>Creates the document instance for a key.</summary>
/// <remarks>
/// <para>
/// The seam that keeps <c>IDocumentManager</c> free of any knowledge of concrete document types.
/// Features register a factory for the kinds they own; the manager only ever sees
/// <see cref="IDocument"/>. Adding a new document kind therefore requires no change to the
/// manager - which is the whole point of the extensibility model.
/// </para>
/// </remarks>
public interface IDocumentFactory
{
    /// <summary>Whether this factory can create documents for <paramref name="kind"/>.</summary>
    bool CanCreate(DocumentKind kind);

    /// <summary>
    /// Creates the document for <paramref name="key"/>.
    /// </summary>
    /// <remarks>
    /// Implementations must return promptly and load content asynchronously - the manager is
    /// called on the UI thread, and a synchronous load here would freeze the shell.
    /// </remarks>
    IDocument Create(DocumentKey key);
}
