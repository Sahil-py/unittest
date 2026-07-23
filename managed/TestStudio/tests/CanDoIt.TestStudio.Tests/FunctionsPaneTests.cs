using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.Services.Abi;
using CanDoIt.TestStudio.Services.Documents;
using CanDoIt.TestStudio.Services.Navigation;
using CanDoIt.TestStudio.Services.Workspace;
using CanDoIt.TestStudio.ViewModels.Documents;
using CanDoIt.TestStudio.ViewModels.Panes;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Verifies the Function Browser end to end over live services: opening a source document lists
/// its functions, and selecting one publishes the selection and resolves its source location.
/// </summary>
public sealed class FunctionsPaneTests : IDisposable
{
    private readonly string _root =
        Path.Combine(Path.GetTempPath(), "candoit-fnpane-" + Guid.NewGuid().ToString("N"));

    private readonly WorkspaceService _workspace = new();
    private readonly AbiProvider _abi;
    private readonly DocumentManager _documents;
    private readonly NavigationService _navigation;
    private readonly SelectionContext _selection = new();
    private readonly FunctionsPaneViewModel _pane;

    public FunctionsPaneTests()
    {
        Directory.CreateDirectory(_root);
        File.WriteAllText(Path.Combine(_root, "math.c"),
            """
            int add(int a, int b)
            {
                return a + b;
            }

            void reset(void)
            {
            }
            """);
        File.WriteAllText(Path.Combine(_root, "empty.c"), "/* nothing here */\n");

        _workspace.Open(_root);
        _abi = new AbiProvider(_workspace);
        _documents = new DocumentManager([new SourceDocumentFactory(_workspace)], new AlwaysAllowCloseGuard());
        _navigation = new NavigationService(_documents);
        _pane = new FunctionsPaneViewModel(
            _abi, _documents, _navigation, _selection, new InlineUiDispatcher());
    }

    public void Dispose()
    {
        _pane.Dispose();
        _abi.Dispose();
        if (Directory.Exists(_root))
        {
            Directory.Delete(_root, recursive: true);
        }
    }

    private DocumentKey Source(string file) => DocumentKey.FunctionSource(Path.Combine(_root, file));

    [Fact]
    public void With_no_document_open_the_pane_is_empty()
    {
        Assert.False(_pane.HasFunctions);
        Assert.Empty(_pane.Functions);
        Assert.False(string.IsNullOrWhiteSpace(_pane.EmptyStateMessage));
    }

    [Fact]
    public void Opening_a_source_document_lists_its_functions()
    {
        _navigation.OpenDocument(Source("math.c"), OpenMode.Pinned);

        Assert.True(_pane.HasFunctions);
        Assert.Equal(2, _pane.Functions.Count);
        Assert.Equal("add", _pane.Functions[0].Name);
        Assert.Equal("reset", _pane.Functions[1].Name);
        Assert.Equal("math.c", _pane.FileName);
    }

    [Fact]
    public void Selecting_a_function_publishes_the_selection_and_resolves_its_location()
    {
        _navigation.OpenDocument(Source("math.c"), OpenMode.Pinned);

        _pane.SelectedFunction = _pane.Functions[0];

        Selection? published = _selection.Current;
        Assert.NotNull(published);
        Assert.Equal(SelectedKind.Function, published!.Kind);

        var function = Assert.IsAssignableFrom<IFunctionSymbol>(published.Model);
        Assert.Equal("add", function.Name);
        Assert.Equal("int", function.ReturnType);
        Assert.Equal(2, function.Parameters.Count);
        Assert.True(function.Location.IsKnown);
        Assert.Equal(1, function.Location.Line);
    }

    [Fact]
    public void Switching_documents_relists_for_the_newly_active_file()
    {
        _navigation.OpenDocument(Source("math.c"), OpenMode.Pinned);
        Assert.Equal(2, _pane.Functions.Count);

        _navigation.OpenDocument(Source("empty.c"), OpenMode.Pinned);

        Assert.Empty(_pane.Functions);
        Assert.False(_pane.HasFunctions);
    }

    [Fact]
    public void Returning_to_a_file_lists_it_again()
    {
        _navigation.OpenDocument(Source("math.c"), OpenMode.Pinned);
        _navigation.OpenDocument(Source("empty.c"), OpenMode.Pinned);

        _navigation.GoBack();   // back to math.c

        Assert.Equal(2, _pane.Functions.Count);
        Assert.Equal("math.c", _pane.FileName);
    }

    [Fact]
    public void Closing_the_last_document_clears_the_pane()
    {
        _navigation.OpenDocument(Source("math.c"), OpenMode.Pinned);
        Assert.True(_pane.HasFunctions);

        _documents.Close(Source("math.c"));

        Assert.False(_pane.HasFunctions);
        Assert.Empty(_pane.Functions);
    }
}
