namespace CanDoIt.TestStudio.Core.Documents;

/// <summary>
/// Decides whether documents with unsaved changes may close.
/// </summary>
/// <remarks>
/// <para>
/// Extracted from the document manager on the Stage 12 review's recommendation: prompting is
/// user interaction, and folding it into the manager would both grow that type's
/// responsibilities and make it untestable without a dialog. The manager decides WHAT closes;
/// this decides WHETHER the user consents.
/// </para>
/// <para>
/// Implementations that save on the user's behalf must complete the save BEFORE returning
/// <c>true</c>, so the manager never closes a document whose work is still pending.
/// </para>
/// </remarks>
public interface IDocumentCloseGuard
{
    /// <summary>
    /// Asks whether <paramref name="dirtyDocuments"/> may close.
    /// </summary>
    /// <returns>True to proceed with closing; false to abort the entire operation.</returns>
    /// <remarks>
    /// Called ONCE with every affected dirty document (Stage 8.2 E8), never once per document -
    /// closing a project with six dirty editors must not produce six dialogs.
    /// </remarks>
    bool ConfirmClose(IReadOnlyList<IDocument> dirtyDocuments);
}

/// <summary>A guard that always permits closing. The default when nothing can be dirty.</summary>
public sealed class AlwaysAllowCloseGuard : IDocumentCloseGuard
{
    /// <inheritdoc />
    public bool ConfirmClose(IReadOnlyList<IDocument> dirtyDocuments) => true;
}
