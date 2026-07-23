using CanDoIt.TestStudio.Core;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Navigation;
using CanDoIt.TestStudio.Core.Projects;
using CanDoIt.TestStudio.Core.Session;
using CanDoIt.TestStudio.Core.Theming;
using CanDoIt.TestStudio.Core.Workspace;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Shared lightweight fakes for shell/command tests.</summary>
internal sealed class FakeThemeApplier : IThemeApplier
{
    public ThemeVariant Current { get; private set; } = ThemeVariant.Light;
    public void Apply(ThemeVariant variant) => Current = variant;
}

internal sealed class FakeApplicationControl : IApplicationControl
{
    public void RequestExit() { }
}

internal sealed class FakeFileDialogService : IFileDialogService
{
    /// <summary>Returns null - the user cancelling, which must be a clean no-op.</summary>
    public string? PromptOpenProject() => null;
}

internal sealed class FakeFolderDialogService : IFolderDialogService
{
    /// <summary>Returns null - the user cancelling, which must be a clean no-op.</summary>
    public string? PromptOpenFolder() => null;
}

/// <summary>In-memory Recent Workspaces for shell/command tests.</summary>
internal sealed class FakeRecentWorkspaces : IRecentWorkspaces
{
    private readonly List<RecentWorkspace> _items = [];

    public IReadOnlyList<RecentWorkspace> Items => _items;

    public event EventHandler? Changed;

    public void Add(string path)
    {
        _items.RemoveAll(r => string.Equals(r.Path, path, StringComparison.OrdinalIgnoreCase));
        _items.Insert(0, new RecentWorkspace(path, DateTimeOffset.Now));
        Changed?.Invoke(this, EventArgs.Empty);
    }
}

/// <summary>A workspace service whose current workspace is set directly by the test.</summary>
internal sealed class FakeWorkspaceService : IWorkspaceService
{
    public Workspace? Current { get; private set; }

    public event EventHandler? CurrentChanged;

    /// <summary>Not exercised by these tests; opening is driven via <see cref="SetCurrent"/>.</summary>
    public WorkspaceOpenResult Open(string folderPath) =>
        WorkspaceOpenResult.Failure("Not supported by the fake.");

    public void Close() => SetCurrent(null);

    /// <summary>Sets the current workspace and notifies, as a real open/close would.</summary>
    public void SetCurrent(Workspace? workspace)
    {
        Current = workspace;
        CurrentChanged?.Invoke(this, EventArgs.Empty);
    }
}

/// <summary>Records navigation requests without touching a real document manager.</summary>
internal sealed class RecordingNavigationService : INavigationService
{
    public List<(DocumentKey Key, OpenMode Mode)> Opened { get; } = [];

    public event EventHandler<WorkspaceSurface>? Navigated;
    public event EventHandler<DocumentKey>? LocationChanged;

    public bool NavigateTo(WorkspaceSurface surface)
    {
        Navigated?.Invoke(this, surface);
        return true;
    }

    public void OpenDocument(DocumentKey key, OpenMode mode)
    {
        Opened.Add((key, mode));
        Location = key;
        LocationChanged?.Invoke(this, key);
    }

    public DocumentKey? Location { get; private set; }
    public bool CanGoBack => false;
    public bool CanGoForward => false;
    public void GoBack() { }
    public void GoForward() { }
}
