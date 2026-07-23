using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Navigation;
using CanDoIt.TestStudio.Core.Session;
using CanDoIt.TestStudio.Core.Workspace;

namespace CanDoIt.TestStudio.Services.Session;

/// <summary>
/// Captures and restores the working session by driving the PUBLIC service APIs.
/// </summary>
/// <remarks>
/// <para>
/// A thin coordinator, not a new owner of state. It reads the document set from
/// <see cref="IDocumentManager"/> to save, and on restore it opens the workspace through
/// <see cref="IWorkspaceService"/> and reopens documents through <see cref="INavigationService"/> -
/// exactly the calls a user makes by hand. It never reconstructs internal state directly, so the
/// frozen services remain the sole owners of their state.
/// </para>
/// <para>
/// Restoration is best-effort (Commandment 10): a vanished workspace, deleted files, an unknown
/// document kind or a corrupt file each cause only that item to be skipped. Startup is never
/// blocked and nothing is thrown.
/// </para>
/// </remarks>
public sealed class SessionCoordinator
{
    private readonly ISessionStore _store;
    private readonly IWorkspaceService _workspace;
    private readonly INavigationService _navigation;
    private readonly IDocumentManager _documents;

    /// <summary>Creates the coordinator over the services it drives.</summary>
    public SessionCoordinator(
        ISessionStore store,
        IWorkspaceService workspace,
        INavigationService navigation,
        IDocumentManager documents)
    {
        _store = store ?? throw new ArgumentNullException(nameof(store));
        _workspace = workspace ?? throw new ArgumentNullException(nameof(workspace));
        _navigation = navigation ?? throw new ArgumentNullException(nameof(navigation));
        _documents = documents ?? throw new ArgumentNullException(nameof(documents));
    }

    /// <summary>Captures the current session and writes it.</summary>
    public void Save()
    {
        var documents = _documents.Documents.Select(e => Persist(e.Key)).ToList();
        PersistedDocumentKey? active = _documents.Active is { } a ? Persist(a.Key) : null;

        _store.Save(new SessionState(
            SessionState.CurrentVersion,
            _workspace.Current?.RootPath,
            documents,
            active));
    }

    /// <summary>
    /// Restores the last session: opens the workspace, reopens documents, activates the last one.
    /// </summary>
    /// <returns>True if at least one document was reopened; false if there was nothing to restore.</returns>
    public bool Restore()
    {
        SessionState? state = _store.Load();
        if (state is null)
        {
            return false;
        }

        // 1. Workspace FIRST - documents can only be resolved against an open workspace. A folder
        //    that has since been deleted or become unreadable is skipped; the rest still restores.
        if (!string.IsNullOrEmpty(state.WorkspacePath) && Directory.Exists(state.WorkspacePath))
        {
            _workspace.Open(state.WorkspacePath);   // best-effort: a failure just means no tree
        }

        // 2. Reopen each document that can still be restored, in saved order. Each open is
        //    guarded independently: one document that cannot be created (an unknown kind with no
        //    factory, say) is skipped, never aborting the rest (Commandment 10).
        int restored = 0;
        foreach (PersistedDocumentKey persisted in state.Documents)
        {
            if (!TryToKey(persisted, out DocumentKey key) || !IsRestorable(key))
            {
                continue;
            }

            try
            {
                _navigation.OpenDocument(key, OpenMode.Pinned);
                restored++;
            }
            catch
            {
                // No factory for this kind, or the document threw while constructing. Skip it.
            }
        }

        // 3. Activate the previously active document, if it is among those restored. Activation is
        //    a lighter operation than opening, so it goes through the manager directly.
        if (state.Active is { } activeDto
            && TryToKey(activeDto, out DocumentKey activeKey)
            && _documents.Documents.Any(e => e.Key.Equals(activeKey)))
        {
            _documents.Activate(activeKey);
        }

        return restored > 0;
    }

    /// <summary>Whether a document can be reopened right now.</summary>
    /// <remarks>
    /// A source document needs its file to still be inside the open workspace; if the file was
    /// deleted or the workspace did not open, it is skipped rather than reopened to an error. All
    /// other kinds are shell/feature documents that stand on their own.
    /// </remarks>
    private bool IsRestorable(DocumentKey key) =>
        key.Kind != DocumentKind.FunctionSource
        || _workspace.Current?.ResolveFile(key.SubjectKey) is not null;

    private static PersistedDocumentKey Persist(DocumentKey key) =>
        new(key.Kind.ToString(), key.SubjectKey, key.ViewIndex);

    private bool TryToKey(PersistedDocumentKey persisted, out DocumentKey key)
    {
        if (Enum.TryParse(persisted.Kind, out DocumentKind kind))
        {
            // Use the raw constructor: the stored subject is ALREADY normalised, so re-running a
            // factory would be redundant. This reproduces the exact identity that was saved.
            key = new DocumentKey(kind, persisted.Subject, persisted.ViewIndex);
            return true;
        }

        // An unknown kind means a document from a newer build; skip it (best-effort).
        key = default;
        return false;
    }
}
