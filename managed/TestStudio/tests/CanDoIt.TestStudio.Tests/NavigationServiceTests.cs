using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Navigation;
using CanDoIt.TestStudio.Services.Documents;
using CanDoIt.TestStudio.Services.Navigation;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Verifies surface navigation, the Stage 7 (A1) re-entrancy guard, and - the M2 addition -
/// navigation as the single document-opening path with back/forward history.
/// </summary>
public sealed class NavigationServiceTests
{
    private sealed class StubDocument(DocumentKey key) : IDocument
    {
        public DocumentKey Key { get; } = key;
        public string Title => Key.Kind.ToString();
        public bool CanSave => false;
        public bool IsDirty => false;
        public void Dispose() { }
    }

    private sealed class AnyFactory : IDocumentFactory
    {
        public bool CanCreate(DocumentKind kind) => true;
        public IDocument Create(DocumentKey key) => new StubDocument(key);
    }

    private static NavigationService NewService(out DocumentManager documents)
    {
        documents = new DocumentManager([new AnyFactory()], new AlwaysAllowCloseGuard());
        return new NavigationService(documents);
    }

    private static DocumentKey Source(string path) => DocumentKey.FunctionSource(path);

    // ---- surface navigation (unchanged behaviour) --------------------------------------

    [Fact]
    public void Unavailable_surface_does_not_navigate()
    {
        NavigationService service = NewService(out _);

        // Nothing registered yet: navigation is refused rather than firing into the void.
        Assert.False(service.NavigateTo(WorkspaceSurface.Explorer));
    }

    [Fact]
    public void Registered_surface_navigates_and_raises_the_event()
    {
        NavigationService service = NewService(out _);
        service.RegisterSurface(WorkspaceSurface.Explorer);

        WorkspaceSurface? seen = null;
        service.Navigated += (_, surface) => seen = surface;

        Assert.True(service.NavigateTo(WorkspaceSurface.Explorer));
        Assert.Equal(WorkspaceSurface.Explorer, seen);
    }

    [Fact]
    public void Re_entrant_navigation_is_dropped_not_recursed()
    {
        NavigationService service = NewService(out _);
        service.RegisterSurface(WorkspaceSurface.Explorer);
        service.RegisterSurface(WorkspaceSurface.Results);

        int reentrantResult = 1;
        int calls = 0;

        service.Navigated += (_, _) =>
        {
            calls++;
            if (calls == 1)
            {
                reentrantResult = service.NavigateTo(WorkspaceSurface.Results) ? 1 : 0;
            }
        };

        service.NavigateTo(WorkspaceSurface.Explorer);

        Assert.Equal(0, reentrantResult);   // inner navigation refused
        Assert.Equal(1, calls);             // handler ran once, no recursion
    }

    // ---- document navigation (Commandment 3) -------------------------------------------

    [Fact]
    public void Opening_a_document_routes_through_the_manager_and_sets_location()
    {
        NavigationService service = NewService(out DocumentManager documents);
        DocumentKey a = Source("a.c");

        DocumentKey? raised = null;
        service.LocationChanged += (_, key) => raised = key;

        service.OpenDocument(a, OpenMode.Pinned);

        Assert.Single(documents.Documents);
        Assert.Equal(a, documents.Documents[0].Key);
        Assert.Equal(a, service.Location);
        Assert.Equal(a, raised);
        Assert.False(service.CanGoBack);
    }

    [Fact]
    public void Opening_a_second_document_records_the_first_in_back_history()
    {
        NavigationService service = NewService(out _);
        service.OpenDocument(Source("a.c"), OpenMode.Pinned);
        service.OpenDocument(Source("b.c"), OpenMode.Pinned);

        Assert.True(service.CanGoBack);
        Assert.False(service.CanGoForward);
        Assert.Equal(Source("b.c"), service.Location);
    }

    [Fact]
    public void Reopening_the_current_document_does_not_grow_history()
    {
        NavigationService service = NewService(out _);
        service.OpenDocument(Source("a.c"), OpenMode.Pinned);

        // Activating the document you are already on is not a move; Back must stay empty.
        service.OpenDocument(Source("a.c"), OpenMode.Pinned);

        Assert.False(service.CanGoBack);
    }

    [Fact]
    public void Back_then_forward_returns_to_where_you_were()
    {
        NavigationService service = NewService(out _);
        service.OpenDocument(Source("a.c"), OpenMode.Pinned);
        service.OpenDocument(Source("b.c"), OpenMode.Pinned);

        service.GoBack();
        Assert.Equal(Source("a.c"), service.Location);
        Assert.True(service.CanGoForward);

        service.GoForward();
        Assert.Equal(Source("b.c"), service.Location);
        Assert.False(service.CanGoForward);
    }

    [Fact]
    public void A_new_navigation_after_going_back_truncates_the_forward_trail()
    {
        NavigationService service = NewService(out _);
        service.OpenDocument(Source("a.c"), OpenMode.Pinned);
        service.OpenDocument(Source("b.c"), OpenMode.Pinned);
        service.GoBack();                                       // back to a, forward holds b

        service.OpenDocument(Source("c.c"), OpenMode.Pinned);   // departs the trail

        Assert.False(service.CanGoForward);                     // b is no longer reachable
        Assert.Equal(Source("c.c"), service.Location);
    }

    [Fact]
    public void Back_reopens_a_document_that_was_closed()
    {
        NavigationService service = NewService(out DocumentManager documents);
        service.OpenDocument(Source("a.c"), OpenMode.Pinned);
        service.OpenDocument(Source("b.c"), OpenMode.Pinned);

        documents.Close(Source("a.c"));   // user closed the earlier tab
        service.GoBack();

        // History is by identity, so Back recreates it rather than failing.
        Assert.Equal(Source("a.c"), service.Location);
        Assert.Contains(documents.Documents, e => e.Key.Equals(Source("a.c")));
    }

    [Fact]
    public void Back_with_no_history_is_a_no_op()
    {
        NavigationService service = NewService(out _);
        service.OpenDocument(Source("a.c"), OpenMode.Pinned);

        service.GoBack();   // nothing behind

        Assert.Equal(Source("a.c"), service.Location);
        Assert.False(service.CanGoForward);
    }
}
