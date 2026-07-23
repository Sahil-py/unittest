using CanDoIt.TestStudio.Services.Commands;
using CanDoIt.TestStudio.ViewModels;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.Services.Documents;
using CanDoIt.TestStudio.Services.Navigation;
using CanDoIt.TestStudio.Services.Workspace;
using CanDoIt.TestStudio.ViewModels.Documents;
using CanDoIt.TestStudio.ViewModels.Explorer;
using CanDoIt.TestStudio.ViewModels.Panes;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// End-to-end (minus the View) verification of the M3 vertical slice: opening a folder flows
/// through every real layer - WorkspaceService -> Explorer -> Selection -> Properties, and a file
/// activation -> NavigationService -> DocumentManager -> SourceDocument. Real filesystem (temp
/// dir), no fakes, no UI automation.
/// </summary>
public sealed class WorkspaceIntegrationTests : IDisposable
{
    private readonly string _root =
        Path.Combine(Path.GetTempPath(), "candoit-ws-int-" + Guid.NewGuid().ToString("N"));

    private readonly WorkspaceService _workspace = new();
    private readonly SelectionContext _selection = new();
    private readonly NavigationService _navigation;
    private readonly DocumentManager _documents;
    private readonly ExplorerPaneViewModel _explorer;
    private readonly PropertiesPaneViewModel _properties;

    public WorkspaceIntegrationTests()
    {
        Directory.CreateDirectory(Path.Combine(_root, "src"));
        File.WriteAllText(Path.Combine(_root, "src", "a.c"), "int a(void){return 1;}");
        File.WriteAllText(Path.Combine(_root, "src", "b.c"), "int b(void){return 2;}");
        File.WriteAllText(Path.Combine(_root, "readme.md"), "# hello");

        _documents = new DocumentManager(
            [new SourceDocumentFactory(_workspace)], new AlwaysAllowCloseGuard());
        _navigation = new NavigationService(_documents);

        var dispatcher = new InlineUiDispatcher();
        _explorer = new ExplorerPaneViewModel(_workspace, _selection, _navigation, dispatcher, new EmptyAbiProvider(), new GeneratedTestStore(), new CommandRegistry());
        _properties = new PropertiesPaneViewModel(_selection, dispatcher);
    }

    public void Dispose()
    {
        _explorer.Dispose();
        _properties.Dispose();
        if (Directory.Exists(_root))
        {
            Directory.Delete(_root, recursive: true);
        }
    }

    private ExplorerNodeViewModel OpenAndGetSrcFolder()
    {
        _workspace.Open(_root);
        // Root is auto-expanded; find the "src" folder among the root's children.
        ExplorerNodeViewModel root = _explorer.Roots[0];
        return root.Children.First(c => c.Title == "src");
    }

    [Fact]
    public void Opening_a_folder_populates_the_explorer()
    {
        Assert.False(_explorer.HasWorkspace);

        _workspace.Open(_root);

        Assert.True(_explorer.HasWorkspace);
        Assert.Single(_explorer.Roots);

        ExplorerNodeViewModel root = _explorer.Roots[0];
        Assert.True(root.IsExpanded);
        // Root holds the "src" folder plus "readme.md" (folders first).
        Assert.Equal(2, root.Children.Count);
        Assert.Equal("src", root.Children[0].Title);
        Assert.Equal("readme.md", root.Children[1].Title);
    }

    [Fact]
    public void Selecting_a_file_updates_the_properties_pane()
    {
        ExplorerNodeViewModel src = OpenAndGetSrcFolder();
        src.IsExpanded = true;
        ExplorerNodeViewModel file = src.Children.First(c => c.Title == "a.c");

        file.IsSelected = true;

        Assert.True(_properties.HasSelection);
        Assert.Equal("File", _properties.Header);
        Assert.Contains(_properties.Rows, r => r.Name == "Path");
    }

    [Fact]
    public void Double_clicking_a_file_opens_a_source_document_through_navigation()
    {
        ExplorerNodeViewModel src = OpenAndGetSrcFolder();
        src.IsExpanded = true;
        ExplorerNodeViewModel file = src.Children.First(c => c.Title == "a.c");

        file.Activate();

        Assert.Single(_documents.Documents);
        IDocument doc = _documents.Documents[0].Document;
        var source = Assert.IsType<SourceDocumentViewModel>(doc);
        Assert.Equal("a.c", source.Title);
        Assert.Contains("int a", source.Text);   // real file contents were loaded
    }

    [Fact]
    public void Closing_the_workspace_clears_the_explorer_and_selection()
    {
        ExplorerNodeViewModel src = OpenAndGetSrcFolder();
        src.IsSelected = true;
        Assert.True(_properties.HasSelection);

        _workspace.Close();

        Assert.False(_explorer.HasWorkspace);
        Assert.Empty(_explorer.Roots);
        Assert.False(_properties.HasSelection);
    }
}
