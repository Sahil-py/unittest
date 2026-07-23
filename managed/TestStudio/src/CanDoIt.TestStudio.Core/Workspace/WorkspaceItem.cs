namespace CanDoIt.TestStudio.Core.Workspace;

/// <summary>Whether a workspace item is a folder or a file.</summary>
public enum WorkspaceItemKind
{
    Folder,
    File
}

/// <summary>
/// One node in the filesystem tree of an open workspace: a folder or a file.
/// </summary>
/// <remarks>
/// Immutable and built once when the workspace is opened. It represents the filesystem only -
/// no source is parsed and no engine is involved (M3). Children are materialised eagerly for a
/// folder; the Explorer still realises its node ViewModels lazily on top of this tree, so a deep
/// tree costs node VMs only where the user expands.
/// </remarks>
public sealed class WorkspaceItem
{
    /// <summary>Creates an item. Use <see cref="Folder"/> / <see cref="File"/> in practice.</summary>
    public WorkspaceItem(string name, string fullPath, WorkspaceItemKind kind, IReadOnlyList<WorkspaceItem> children)
    {
        Name = name ?? throw new ArgumentNullException(nameof(name));
        FullPath = fullPath ?? throw new ArgumentNullException(nameof(fullPath));
        Kind = kind;
        Children = children ?? throw new ArgumentNullException(nameof(children));
    }

    /// <summary>The display name (the last path segment).</summary>
    public string Name { get; }

    /// <summary>The full path on disk, with original case preserved.</summary>
    public string FullPath { get; }

    /// <summary>Whether this is a folder or a file.</summary>
    public WorkspaceItemKind Kind { get; }

    /// <summary>Child items. Empty for a file; folders-first, then files, each alphabetical.</summary>
    public IReadOnlyList<WorkspaceItem> Children { get; }

    /// <summary>The file extension in lower case (including the dot), or empty for a folder.</summary>
    public string Extension =>
        Kind == WorkspaceItemKind.File ? System.IO.Path.GetExtension(Name).ToLowerInvariant() : string.Empty;

    /// <summary>Creates a folder item.</summary>
    public static WorkspaceItem Folder(string name, string fullPath, IReadOnlyList<WorkspaceItem> children) =>
        new(name, fullPath, WorkspaceItemKind.Folder, children);

    /// <summary>Creates a file item (a leaf).</summary>
    public static WorkspaceItem File(string name, string fullPath) =>
        new(name, fullPath, WorkspaceItemKind.File, []);
}
