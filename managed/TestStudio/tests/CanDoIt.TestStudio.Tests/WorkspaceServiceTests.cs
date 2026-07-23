using CanDoIt.TestStudio.Core.Workspace;
using CanDoIt.TestStudio.Services.Workspace;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies folder opening, enumeration, the ignore list, and failure handling.</summary>
public sealed class WorkspaceServiceTests : IDisposable
{
    private readonly string _root =
        Path.Combine(Path.GetTempPath(), "candoit-ws-" + Guid.NewGuid().ToString("N"));

    public WorkspaceServiceTests() => Directory.CreateDirectory(_root);

    public void Dispose()
    {
        if (Directory.Exists(_root))
        {
            Directory.Delete(_root, recursive: true);
        }
    }

    private void Write(string relative, string content = "x")
    {
        string full = Path.Combine(_root, relative);
        Directory.CreateDirectory(Path.GetDirectoryName(full)!);
        File.WriteAllText(full, content);
    }

    [Fact]
    public void Opening_a_folder_builds_a_tree_and_raises_the_event()
    {
        Write("src/a.c");
        Write("readme.md");

        var service = new WorkspaceService();
        int changed = 0;
        service.CurrentChanged += (_, _) => changed++;

        WorkspaceOpenResult result = service.Open(_root);

        Assert.True(result.IsSuccess);
        Assert.NotNull(service.Current);
        Assert.Equal(1, changed);
        Assert.Equal(2, result.Workspace!.FileCount);   // a.c + readme.md
    }

    [Fact]
    public void Folders_come_before_files_and_each_group_is_sorted()
    {
        Write("zebra.c");
        Write("apple.c");
        Write("lib/x.c");

        var result = new WorkspaceService().Open(_root);
        WorkspaceItem root = result.Workspace!.Root;

        Assert.Equal(WorkspaceItemKind.Folder, root.Children[0].Kind);   // lib first
        Assert.Equal("lib", root.Children[0].Name);
        Assert.Equal("apple.c", root.Children[1].Name);                  // then sorted files
        Assert.Equal("zebra.c", root.Children[2].Name);
    }

    [Fact]
    public void Build_output_and_tool_folders_are_ignored()
    {
        Write("src/a.c");
        Write("bin/junk.dll");
        Write("obj/junk.o");
        Write(".git/config");
        Write("node_modules/pkg/index.js");

        var result = new WorkspaceService().Open(_root);

        // Only src/a.c survives; every ignored folder is skipped whole.
        Assert.Equal(1, result.Workspace!.FileCount);
        Assert.DoesNotContain(result.Workspace.Root.Children, c => c.Name is "bin" or "obj" or ".git" or "node_modules");
    }

    [Fact]
    public void Enumeration_recurses_into_nested_folders()
    {
        Write("a/b/c/deep.c");

        var result = new WorkspaceService().Open(_root);

        Assert.Equal(1, result.Workspace!.FileCount);
        Assert.NotNull(result.Workspace.ResolveFile(
            CanDoIt.TestStudio.Core.Documents.DocumentKey.FunctionSource(
                Path.Combine(_root, "a", "b", "c", "deep.c")).SubjectKey));
    }

    [Fact]
    public void A_missing_folder_fails_without_throwing_and_leaves_current_unchanged()
    {
        Write("a.c");
        var service = new WorkspaceService();
        service.Open(_root);                       // a valid workspace is open
        Workspace? before = service.Current;

        WorkspaceOpenResult result = service.Open(Path.Combine(_root, "does-not-exist"));

        Assert.False(result.IsSuccess);
        Assert.NotNull(result.Error);
        Assert.Same(before, service.Current);      // a failed open never discards the open one
    }

    [Fact]
    public void An_empty_path_fails_cleanly()
    {
        WorkspaceOpenResult result = new WorkspaceService().Open("   ");

        Assert.False(result.IsSuccess);
        Assert.NotNull(result.Error);
    }

    [Fact]
    public void Closing_clears_the_current_workspace()
    {
        Write("a.c");
        var service = new WorkspaceService();
        service.Open(_root);

        service.Close();

        Assert.Null(service.Current);
    }
}
