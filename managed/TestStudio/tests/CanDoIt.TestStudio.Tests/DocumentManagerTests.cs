using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Services.Documents;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// The document model's behaviour contract. Every rule the UX contract states about documents is
/// asserted here, with no WPF anywhere - which is the entire reason the manager is a pure model.
/// </summary>
public sealed class DocumentManagerTests
{
    // ---- test doubles -------------------------------------------------------------------

    private sealed class FakeDocument(DocumentKey key, bool canSave = false) : IDocument
    {
        public DocumentKey Key { get; } = key;
        public string Title => Key.SubjectKey;
        public bool CanSave { get; } = canSave;
        public bool IsDirty { get; set; }
        public bool Disposed { get; private set; }
        public void Dispose() => Disposed = true;
    }

    private sealed class FakeFactory : IDocumentFactory
    {
        public List<FakeDocument> Created { get; } = [];
        public bool CanCreate(DocumentKind kind) => true;

        public IDocument Create(DocumentKey key)
        {
            // TestEditor is the only editable kind, mirroring the real document catalogue.
            var doc = new FakeDocument(key, canSave: key.Kind == DocumentKind.TestEditor);
            Created.Add(doc);
            return doc;
        }
    }

    private sealed class RefusingGuard : IDocumentCloseGuard
    {
        public int Calls { get; private set; }
        public int LastCount { get; private set; }

        public bool ConfirmClose(IReadOnlyList<IDocument> dirtyDocuments)
        {
            Calls++;
            LastCount = dirtyDocuments.Count;
            return false;
        }
    }

    private sealed class CountingGuard : IDocumentCloseGuard
    {
        public int Calls { get; private set; }
        public int LastCount { get; private set; }

        public bool ConfirmClose(IReadOnlyList<IDocument> dirtyDocuments)
        {
            Calls++;
            LastCount = dirtyDocuments.Count;
            return true;
        }
    }

    private static DocumentManager NewManager(out FakeFactory factory, IDocumentCloseGuard? guard = null)
    {
        factory = new FakeFactory();
        return new DocumentManager([factory], guard ?? new AlwaysAllowCloseGuard());
    }

    private static DocumentKey Source(string path) => DocumentKey.FunctionSource(path);
    private static DocumentKey Editor(string unit, string fn) => DocumentKey.TestEditor(unit, fn);

    // ---- identity -----------------------------------------------------------------------

    [Fact]
    public void Keys_differing_only_by_path_separator_or_case_are_the_same_document()
    {
        // The classic Windows duplicate-tab bug: "src/a.c" and "src\A.c" are one file.
        Assert.Equal(Source(@"src\A.c"), Source("src/a.c"));
    }

    [Fact]
    public void ViewIndex_distinguishes_split_views_but_defaults_to_zero()
    {
        DocumentKey first = Source("a.c");
        var second = new DocumentKey(DocumentKind.FunctionSource, "a.c", ViewIndex: 1);

        Assert.Equal(0, first.ViewIndex);
        Assert.NotEqual(first, second);
    }

    [Fact]
    public void Opening_the_same_key_twice_activates_rather_than_duplicating()
    {
        DocumentManager manager = NewManager(out FakeFactory factory);

        manager.Open(Source("a.c"), OpenMode.Pinned);
        manager.Open(Source("a.c"), OpenMode.Pinned);

        Assert.Single(manager.Documents);
        Assert.Single(factory.Created);           // the second open created nothing
    }

    // ---- preview / pinned ---------------------------------------------------------------

    [Fact]
    public void A_new_preview_evicts_the_previous_preview()
    {
        DocumentManager manager = NewManager(out FakeFactory factory);

        manager.Open(Source("a.c"), OpenMode.Preview);
        manager.Open(Source("b.c"), OpenMode.Preview);

        Assert.Single(manager.Documents);
        Assert.Equal(Source("b.c"), manager.Documents[0].Key);
        Assert.True(factory.Created[0].Disposed);   // evicted document was disposed
    }

    [Fact]
    public void Pinned_documents_are_never_evicted_by_a_preview()
    {
        DocumentManager manager = NewManager(out _);

        manager.Open(Source("pinned.c"), OpenMode.Pinned);
        manager.Open(Source("p1.c"), OpenMode.Preview);
        manager.Open(Source("p2.c"), OpenMode.Preview);

        // The pinned one plus exactly one preview.
        Assert.Equal(2, manager.Documents.Count);
        Assert.Contains(manager.Documents, d => d.Key == Source("pinned.c"));
        Assert.Single(manager.Documents, d => d.Mode == OpenMode.Preview);
    }

    [Fact]
    public void At_most_one_preview_exists_at_any_time()
    {
        DocumentManager manager = NewManager(out _);

        for (int i = 0; i < 10; i++)
        {
            manager.Open(Source($"f{i}.c"), OpenMode.Preview);
            Assert.True(manager.Documents.Count(d => d.Mode == OpenMode.Preview) <= 1);
        }
    }

    [Fact]
    public void Opening_an_existing_preview_as_pinned_promotes_it_in_place()
    {
        DocumentManager manager = NewManager(out FakeFactory factory);
        manager.Open(Source("a.c"), OpenMode.Preview);

        manager.Open(Source("a.c"), OpenMode.Pinned);

        Assert.Single(manager.Documents);
        Assert.Equal(OpenMode.Pinned, manager.Documents[0].Mode);
        Assert.Single(factory.Created);            // promoted, not recreated
    }

    [Fact]
    public void Promotion_preserves_tab_order()
    {
        DocumentManager manager = NewManager(out _);
        manager.Open(Source("first.c"), OpenMode.Pinned);
        manager.Open(Source("second.c"), OpenMode.Preview);
        manager.Open(Source("third.c"), OpenMode.Pinned);

        manager.NotifyEdited(Source("second.c"));

        // The promoted document must not jump to the end of the strip under the user's cursor.
        Assert.Equal(
            new[] { Source("first.c"), Source("second.c"), Source("third.c") },
            manager.Documents.Select(d => d.Key));
    }

    /// <summary>Stage 8.2 E1 — the data-loss window.</summary>
    [Fact]
    public void Editing_promotes_before_the_edit_so_a_dirty_preview_can_never_be_evicted()
    {
        DocumentManager manager = NewManager(out FakeFactory factory);
        manager.Open(Editor("u.c", "Calc"), OpenMode.Preview);

        // The caller promotes FIRST, then applies the edit.
        manager.NotifyEdited(Editor("u.c", "Calc"));
        factory.Created[0].IsDirty = true;

        // A subsequent preview must not be able to evict the now-dirty document.
        manager.Open(Source("other.c"), OpenMode.Preview);

        Assert.Contains(manager.Documents, d => d.Key == Editor("u.c", "Calc"));
        Assert.False(factory.Created[0].Disposed);
    }

    [Fact]
    public void NotifyEdited_is_idempotent_and_safe_for_unknown_keys()
    {
        DocumentManager manager = NewManager(out _);
        manager.Open(Source("a.c"), OpenMode.Preview);

        manager.NotifyEdited(Source("a.c"));
        manager.NotifyEdited(Source("a.c"));
        manager.NotifyEdited(Source("never-opened.c"));   // must not throw

        Assert.Equal(OpenMode.Pinned, manager.Documents[0].Mode);
    }

    // ---- closing ------------------------------------------------------------------------

    [Fact]
    public void Closing_removes_and_disposes_in_the_same_operation()
    {
        DocumentManager manager = NewManager(out FakeFactory factory);
        manager.Open(Source("a.c"), OpenMode.Pinned);

        Assert.True(manager.Close(Source("a.c")));

        Assert.Empty(manager.Documents);
        Assert.True(factory.Created[0].Disposed);
    }

    [Fact]
    public void Closing_an_unopened_document_reports_false_and_changes_nothing()
    {
        DocumentManager manager = NewManager(out _);
        manager.Open(Source("a.c"), OpenMode.Pinned);

        Assert.False(manager.Close(Source("missing.c")));
        Assert.Single(manager.Documents);
    }

    [Fact]
    public void A_refused_guard_closes_nothing_and_disposes_nothing()
    {
        var guard = new RefusingGuard();
        DocumentManager manager = NewManager(out FakeFactory factory, guard);
        manager.Open(Editor("u.c", "Calc"), OpenMode.Pinned);
        factory.Created[0].IsDirty = true;

        Assert.False(manager.Close(Editor("u.c", "Calc")));

        Assert.Single(manager.Documents);
        Assert.False(factory.Created[0].Disposed);
        Assert.Equal(1, guard.Calls);
    }

    [Fact]
    public void A_clean_document_closes_without_consulting_the_guard()
    {
        var guard = new CountingGuard();
        DocumentManager manager = NewManager(out _, guard);
        manager.Open(Source("a.c"), OpenMode.Pinned);   // read-only, never dirty

        Assert.True(manager.Close(Source("a.c")));
        Assert.Equal(0, guard.Calls);   // no needless prompt
    }

    /// <summary>Stage 8.2 E8 — one prompt for the whole operation.</summary>
    [Fact]
    public void Closing_many_prompts_once_for_every_dirty_document()
    {
        var guard = new CountingGuard();
        DocumentManager manager = NewManager(out FakeFactory factory, guard);

        DocumentKey[] keys =
        [
            Editor("u.c", "A"), Editor("u.c", "B"), Editor("u.c", "C")
        ];

        foreach (DocumentKey key in keys)
        {
            manager.Open(key, OpenMode.Pinned);
        }

        foreach (FakeDocument doc in factory.Created)
        {
            doc.IsDirty = true;
        }

        Assert.True(manager.CloseMany(keys));

        Assert.Equal(1, guard.Calls);       // ONE dialog, not three
        Assert.Equal(3, guard.LastCount);   // covering all three
        Assert.Empty(manager.Documents);
    }

    [Fact]
    public void Closing_many_is_all_or_nothing_when_refused()
    {
        var guard = new RefusingGuard();
        DocumentManager manager = NewManager(out FakeFactory factory, guard);

        manager.Open(Editor("u.c", "A"), OpenMode.Pinned);
        manager.Open(Source("clean.c"), OpenMode.Pinned);
        factory.Created[0].IsDirty = true;

        bool closed = manager.CloseMany([Editor("u.c", "A"), Source("clean.c")]);

        Assert.False(closed);
        Assert.Equal(2, manager.Documents.Count);   // the clean one survived too
    }

    // ---- activation ---------------------------------------------------------------------

    [Fact]
    public void Opening_activates_the_new_document_and_only_it()
    {
        DocumentManager manager = NewManager(out _);
        manager.Open(Source("a.c"), OpenMode.Pinned);
        manager.Open(Source("b.c"), OpenMode.Pinned);

        Assert.Equal(Source("b.c"), manager.Active!.Value.Key);
        Assert.Single(manager.Documents, d => d.IsActive);
    }

    [Fact]
    public void Closing_the_active_document_activates_its_neighbour()
    {
        DocumentManager manager = NewManager(out _);
        manager.Open(Source("a.c"), OpenMode.Pinned);
        manager.Open(Source("b.c"), OpenMode.Pinned);
        manager.Open(Source("c.c"), OpenMode.Pinned);
        manager.Activate(Source("b.c"));

        manager.Close(Source("b.c"));

        // "c" slid into b's slot and takes focus - the behaviour of every tabbed editor.
        Assert.Equal(Source("c.c"), manager.Active!.Value.Key);
    }

    [Fact]
    public void Closing_the_last_document_leaves_nothing_active()
    {
        DocumentManager manager = NewManager(out _);
        manager.Open(Source("a.c"), OpenMode.Pinned);

        manager.Close(Source("a.c"));

        Assert.Null(manager.Active);
    }

    // ---- events -------------------------------------------------------------------------

    [Fact]
    public void Events_report_open_activate_promote_and_close()
    {
        DocumentManager manager = NewManager(out _);
        List<string> log = [];

        manager.Opened += (_, e) => log.Add($"opened:{e.Key.SubjectKey}");
        manager.Activated += (_, e) => log.Add($"activated:{e.Key.SubjectKey}");
        manager.ModeChanged += (_, e) => log.Add($"mode:{e.Key.SubjectKey}");
        manager.Closed += (_, e) => log.Add($"closed:{e.Key.SubjectKey}");

        manager.Open(Source("a.c"), OpenMode.Preview);
        manager.NotifyEdited(Source("a.c"));
        manager.Close(Source("a.c"));

        Assert.Equal(
            new[] { "opened:a.c", "activated:a.c", "mode:a.c", "closed:a.c" },
            log);
    }

    [Fact]
    public void Activating_the_already_active_document_raises_nothing()
    {
        DocumentManager manager = NewManager(out _);
        manager.Open(Source("a.c"), OpenMode.Pinned);

        int activations = 0;
        manager.Activated += (_, _) => activations++;
        manager.Activate(Source("a.c"));

        // Re-activation churn would otherwise push duplicate navigation-history entries.
        Assert.Equal(0, activations);
    }

    // ---- composition errors -------------------------------------------------------------

    [Fact]
    public void A_missing_factory_fails_loudly_rather_than_yielding_an_empty_tab()
    {
        var manager = new DocumentManager([], new AlwaysAllowCloseGuard());

        InvalidOperationException error = Assert.Throws<InvalidOperationException>(
            () => manager.Open(Source("a.c"), OpenMode.Pinned));

        Assert.Contains("factory", error.Message, StringComparison.OrdinalIgnoreCase);
    }
}
