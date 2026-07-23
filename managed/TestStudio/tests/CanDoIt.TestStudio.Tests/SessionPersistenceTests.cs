using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Session;
using CanDoIt.TestStudio.Services.Documents;
using CanDoIt.TestStudio.Services.Navigation;
using CanDoIt.TestStudio.Services.Session;
using CanDoIt.TestStudio.Services.Workspace;
using CanDoIt.TestStudio.ViewModels.Documents;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies session save, best-effort restore, and the failure modes of both.</summary>
public sealed class SessionPersistenceTests : IDisposable
{
    private readonly string _dir =
        Path.Combine(Path.GetTempPath(), "candoit-session-" + Guid.NewGuid().ToString("N"));
    private readonly string _workspaceRoot;

    public SessionPersistenceTests()
    {
        Directory.CreateDirectory(_dir);
        _workspaceRoot = Path.Combine(_dir, "ws");
        Directory.CreateDirectory(_workspaceRoot);
        File.WriteAllText(Path.Combine(_workspaceRoot, "a.c"), "int a;");
        File.WriteAllText(Path.Combine(_workspaceRoot, "b.c"), "int b;");
    }

    public void Dispose()
    {
        if (Directory.Exists(_dir))
        {
            Directory.Delete(_dir, recursive: true);
        }
    }

    /// <summary>A full set of live services sharing one session file, as the app wires them.</summary>
    private sealed class Harness(string dir)
    {
        public JsonSessionStore Store { get; } = new(dir);
        public WorkspaceService Workspace { get; } = new();
        public DocumentManager Documents { get; private set; } = null!;
        public NavigationService Navigation { get; private set; } = null!;
        public SessionCoordinator Coordinator { get; private set; } = null!;

        public Harness Build()
        {
            Documents = new DocumentManager([new SourceDocumentFactory(Workspace)], new AlwaysAllowCloseGuard());
            Navigation = new NavigationService(Documents);
            Coordinator = new SessionCoordinator(Store, Workspace, Navigation, Documents);
            return this;
        }
    }

    private DocumentKey Source(string file) => DocumentKey.FunctionSource(Path.Combine(_workspaceRoot, file));

    [Fact]
    public void Saving_writes_a_session_file_capturing_workspace_documents_and_active()
    {
        Harness h = new Harness(_dir).Build();
        h.Workspace.Open(_workspaceRoot);
        h.Navigation.OpenDocument(Source("a.c"), OpenMode.Pinned);
        h.Navigation.OpenDocument(Source("b.c"), OpenMode.Pinned);
        h.Documents.Activate(Source("a.c"));

        h.Coordinator.Save();

        SessionState? saved = h.Store.Load();
        Assert.NotNull(saved);
        Assert.Equal(SessionState.CurrentVersion, saved!.Version);
        Assert.Equal(h.Workspace.Current!.RootPath, saved.WorkspacePath);
        Assert.Equal(2, saved.Documents.Count);
        Assert.Equal(Source("a.c").SubjectKey, saved.Active!.Subject);
    }

    [Fact]
    public void Restore_reopens_the_workspace_documents_and_active_tab()
    {
        // Session 1: open and save.
        Harness first = new Harness(_dir).Build();
        first.Workspace.Open(_workspaceRoot);
        first.Navigation.OpenDocument(Source("a.c"), OpenMode.Pinned);
        first.Navigation.OpenDocument(Source("b.c"), OpenMode.Pinned);
        first.Documents.Activate(Source("a.c"));
        first.Coordinator.Save();

        // Session 2: a fresh set of services restores from the same file.
        Harness second = new Harness(_dir).Build();
        bool restored = second.Coordinator.Restore();

        Assert.True(restored);
        Assert.Equal(_workspaceRoot, second.Workspace.Current!.RootPath, ignoreCase: true);
        Assert.Equal(2, second.Documents.Documents.Count);
        Assert.Equal(Source("a.c"), second.Documents.Active!.Value.Key);
    }

    [Fact]
    public void A_corrupt_session_file_is_ignored_and_restore_is_a_no_op()
    {
        File.WriteAllText(Path.Combine(_dir, "session.json"), "{ this is not valid json");

        Harness h = new Harness(_dir).Build();
        bool restored = h.Coordinator.Restore();   // must not throw

        Assert.False(restored);
        Assert.Null(h.Workspace.Current);
        Assert.Empty(h.Documents.Documents);
    }

    [Fact]
    public void A_missing_workspace_folder_starts_clean_without_throwing()
    {
        Harness first = new Harness(_dir).Build();
        first.Workspace.Open(_workspaceRoot);
        first.Navigation.OpenDocument(Source("a.c"), OpenMode.Pinned);
        first.Coordinator.Save();

        Directory.Delete(_workspaceRoot, recursive: true);   // the folder is gone at next launch

        Harness second = new Harness(_dir).Build();
        bool restored = second.Coordinator.Restore();

        Assert.False(restored);                 // nothing could be restored
        Assert.Null(second.Workspace.Current);  // no workspace opened
        Assert.Empty(second.Documents.Documents);
    }

    [Fact]
    public void A_deleted_source_file_is_skipped_but_the_rest_restores()
    {
        Harness first = new Harness(_dir).Build();
        first.Workspace.Open(_workspaceRoot);
        first.Navigation.OpenDocument(Source("a.c"), OpenMode.Pinned);
        first.Navigation.OpenDocument(Source("b.c"), OpenMode.Pinned);
        first.Coordinator.Save();

        File.Delete(Path.Combine(_workspaceRoot, "b.c"));   // one file removed

        Harness second = new Harness(_dir).Build();
        bool restored = second.Coordinator.Restore();

        Assert.True(restored);
        Assert.Single(second.Documents.Documents);          // only a.c came back
        Assert.Equal(Source("a.c"), second.Documents.Documents[0].Key);
    }

    [Fact]
    public void Duplicate_document_keys_restore_to_a_single_document()
    {
        // A hand-written / older session with the same key twice must not create two tabs.
        var state = new SessionState(
            SessionState.CurrentVersion,
            _workspaceRoot,
            [Persist(Source("a.c")), Persist(Source("a.c"))],
            Persist(Source("a.c")));
        new JsonSessionStore(_dir).Save(state);

        Harness h = new Harness(_dir).Build();
        bool restored = h.Coordinator.Restore();

        Assert.True(restored);
        Assert.Single(h.Documents.Documents);   // DocumentManager dedupes by identity
    }

    [Fact]
    public void An_unknown_document_kind_is_skipped_best_effort()
    {
        // Only SourceDocumentFactory is registered, so a Welcome key has no factory. Restore must
        // open the source document and skip the unfactoried one rather than throwing.
        var state = new SessionState(
            SessionState.CurrentVersion,
            _workspaceRoot,
            [Persist(DocumentKey.Welcome), Persist(Source("a.c"))],
            null);
        new JsonSessionStore(_dir).Save(state);

        Harness h = new Harness(_dir).Build();
        bool restored = h.Coordinator.Restore();

        Assert.True(restored);
        Assert.Single(h.Documents.Documents);
        Assert.Equal(Source("a.c"), h.Documents.Documents[0].Key);
    }

    [Fact]
    public void Load_returns_null_when_there_is_no_session_file()
    {
        Assert.Null(new JsonSessionStore(_dir).Load());
    }

    private static PersistedDocumentKey Persist(DocumentKey key) =>
        new(key.Kind.ToString(), key.SubjectKey, key.ViewIndex);
}
