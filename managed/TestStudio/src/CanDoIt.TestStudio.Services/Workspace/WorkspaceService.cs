using CanDoIt.TestStudio.Core.Workspace;

namespace CanDoIt.TestStudio.Services.Workspace;

/// <summary>
/// Default <see cref="IWorkspaceService"/>: opens a folder into an in-memory filesystem tree.
/// </summary>
/// <remarks>
/// Enumeration is a plain recursive filesystem walk (no engine, no parsing). Build output and
/// tool folders are skipped so the tree shows the project, not its artefacts. A folder that has
/// vanished or cannot be read is reported as a typed failure, never thrown.
/// </remarks>
public sealed class WorkspaceService : IWorkspaceService
{
    /// <summary>Folder names skipped wholesale: version control, build output and IDE state.</summary>
    private static readonly HashSet<string> IgnoredFolders = new(StringComparer.OrdinalIgnoreCase)
    {
        ".git", ".svn", ".hg",
        "bin", "obj", "build", "out",
        ".vs", ".vscode", ".idea",
        "node_modules", "packages", ".nuget",
    };

    private Core.Workspace.Workspace? _current;

    /// <inheritdoc />
    public Core.Workspace.Workspace? Current => _current;

    /// <inheritdoc />
    public event EventHandler? CurrentChanged;

    /// <inheritdoc />
    public WorkspaceOpenResult Open(string folderPath)
    {
        if (string.IsNullOrWhiteSpace(folderPath))
        {
            return WorkspaceOpenResult.Failure("No folder was given.");
        }

        string full;
        try
        {
            full = Path.GetFullPath(folderPath);
        }
        catch (Exception ex) when (ex is ArgumentException or NotSupportedException or PathTooLongException)
        {
            return WorkspaceOpenResult.Failure($"'{folderPath}' is not a valid folder path.");
        }

        if (!Directory.Exists(full))
        {
            return WorkspaceOpenResult.Failure($"The folder '{full}' does not exist.");
        }

        WorkspaceItem root;
        try
        {
            root = BuildFolder(full);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return WorkspaceOpenResult.Failure($"The folder '{full}' could not be read: {ex.Message}");
        }

        string name = new DirectoryInfo(full).Name;
        var workspace = new Core.Workspace.Workspace(
            string.IsNullOrEmpty(name) ? full : name, full, root);

        _current = workspace;
        CurrentChanged?.Invoke(this, EventArgs.Empty);
        return WorkspaceOpenResult.Success(workspace);
    }

    /// <inheritdoc />
    public void Close()
    {
        if (_current is null)
        {
            return;
        }

        _current = null;
        CurrentChanged?.Invoke(this, EventArgs.Empty);
    }

    /// <summary>Recursively builds a folder item: sub-folders first, then files, each sorted.</summary>
    private static WorkspaceItem BuildFolder(string path)
    {
        var children = new List<WorkspaceItem>();

        foreach (string dir in Directory.EnumerateDirectories(path)
                     .Where(d => !IgnoredFolders.Contains(Path.GetFileName(d)))
                     .OrderBy(Path.GetFileName, StringComparer.OrdinalIgnoreCase))
        {
            children.Add(BuildFolder(dir));
        }

        foreach (string file in Directory.EnumerateFiles(path)
                     .OrderBy(Path.GetFileName, StringComparer.OrdinalIgnoreCase))
        {
            children.Add(WorkspaceItem.File(Path.GetFileName(file), file));
        }

        return WorkspaceItem.Folder(Path.GetFileName(path), path, children);
    }
}
