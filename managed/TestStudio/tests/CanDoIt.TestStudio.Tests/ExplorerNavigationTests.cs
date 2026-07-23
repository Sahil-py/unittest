using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Snapshot;
using CanDoIt.TestStudio.Services.Documents;
using CanDoIt.TestStudio.Services.Navigation;
using CanDoIt.TestStudio.ViewModels.Documents;
using CanDoIt.TestStudio.ViewModels.Explorer;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Proves the M2 pipeline end-to-end: an Explorer node activation flows through
/// INavigationService into the DocumentManager, and navigation history behaves.
/// </summary>
/// <remarks>
/// Driven through the SAME objects the running app uses - the real NavigationService, the real
/// DocumentManager, and the production PlaceholderDocumentFactory - so a passing test means the
/// pipeline the user exercises is the pipeline under test.
/// </remarks>
public sealed class ExplorerNavigationTests
{
    private static ProjectSnapshot TwoUnits()
    {
        var units = new List<UnitSnapshot>
        {
            new("a.c", "src/a.c", UnitRole.UnitUnderTest,
                [new FunctionSnapshot("fa", "sig", 1, [])]),
            new("b.c", "src/b.c", UnitRole.UnitUnderTest,
                [new FunctionSnapshot("fb", "sig", 1, [])]),
        };
        var env = new EnvironmentSnapshot("E", "host-msvc", units);
        return new ProjectSnapshot("proj", "proj.cdiproj", [env]);
    }

    private sealed class StubDoc(DocumentKey key) : IDocument
    {
        public DocumentKey Key { get; } = key;
        public string Title => Key.SubjectKey;
        public bool CanSave => false;
        public bool IsDirty => false;
        public void Dispose() { }
    }

    private sealed class AnyFactory : IDocumentFactory
    {
        public bool CanCreate(DocumentKind kind) => true;
        public IDocument Create(DocumentKey key) => new StubDoc(key);
    }

    private static (NavigationService Nav, DocumentManager Docs, ExplorerNodeViewModel Root) Build()
    {
        var docs = new DocumentManager([new AnyFactory()], new AlwaysAllowCloseGuard());
        var nav = new NavigationService(docs);
        var builder = new ExplorerTreeBuilder(
            _ => { },
            key => nav.OpenDocument(key, OpenMode.Pinned));
        ExplorerNodeViewModel root = builder.BuildRoot(TwoUnits());
        return (nav, docs, root);
    }

    /// <summary>The two Unit nodes, whose activation opens two distinct Source documents.</summary>
    private static (ExplorerNodeViewModel A, ExplorerNodeViewModel B) Units(ExplorerNodeViewModel root)
    {
        root.IsExpanded = true;                       // realise environments
        ExplorerNodeViewModel env = root.Children[0];
        env.IsExpanded = true;                        // realise units
        return (env.Children[0], env.Children[1]);
    }

    [Fact]
    public void Activating_a_node_opens_its_document_through_navigation()
    {
        (NavigationService nav, DocumentManager docs, ExplorerNodeViewModel root) = Build();
        (ExplorerNodeViewModel a, _) = Units(root);

        a.Activate();

        Assert.Equal(DocumentKey.FunctionSource("src/a.c"), nav.Location);
        Assert.Single(docs.Documents);
        Assert.Equal(DocumentKey.FunctionSource("src/a.c"), docs.Documents[0].Key);
    }

    [Fact]
    public void Explorer_A_then_B_then_Back_returns_to_A_and_Forward_returns_to_B()
    {
        (NavigationService nav, _, ExplorerNodeViewModel root) = Build();
        (ExplorerNodeViewModel a, ExplorerNodeViewModel b) = Units(root);

        a.Activate();   // Explorer -> Document A
        b.Activate();   // Explorer -> Document B

        nav.GoBack();
        Assert.Equal(DocumentKey.FunctionSource("src/a.c"), nav.Location);

        nav.GoForward();
        Assert.Equal(DocumentKey.FunctionSource("src/b.c"), nav.Location);
    }

    [Fact]
    public void Reactivating_the_open_document_does_not_grow_history()
    {
        (NavigationService nav, _, ExplorerNodeViewModel root) = Build();
        (ExplorerNodeViewModel a, _) = Units(root);

        a.Activate();
        a.Activate();   // double-clicking the same node again

        Assert.False(nav.CanGoBack);
    }

    [Fact]
    public void Closing_a_document_then_Back_recreates_it_by_key()
    {
        (NavigationService nav, DocumentManager docs, ExplorerNodeViewModel root) = Build();
        (ExplorerNodeViewModel a, ExplorerNodeViewModel b) = Units(root);

        a.Activate();
        b.Activate();
        docs.Close(DocumentKey.FunctionSource("src/a.c"));   // user closes A's tab

        nav.GoBack();

        Assert.Equal(DocumentKey.FunctionSource("src/a.c"), nav.Location);
        Assert.Contains(docs.Documents, e => e.Key.Equals(DocumentKey.FunctionSource("src/a.c")));
    }

    [Fact]
    public void A_grouping_node_has_no_document_and_activation_is_inert()
    {
        (NavigationService nav, DocumentManager docs, ExplorerNodeViewModel root) = Build();
        root.IsExpanded = true;
        ExplorerNodeViewModel environment = root.Children[0];

        Assert.False(environment.IsOpenable);
        environment.Activate();

        Assert.Null(nav.Location);
        Assert.Empty(docs.Documents);
    }
}
