using CanDoIt.TestStudio.Core.Documents;

namespace CanDoIt.TestStudio.Core.Workspace;

/// <summary>
/// An open workspace: a folder on disk and its filesystem tree.
/// </summary>
/// <remarks>
/// Immutable. Besides the tree it holds a flat index from a source document's identity
/// (<see cref="DocumentKey.SubjectKey"/>) to the file's real, original-case path. That index is
/// what lets a <c>SourceDocument</c> be created from nothing but its <see cref="DocumentKey"/>:
/// the key normalises paths (lower-case, forward slashes) for identity, so it cannot itself
/// address the file to load - the workspace resolves the real path back.
/// </remarks>
public sealed class Workspace
{
    private readonly IReadOnlyDictionary<string, string> _filesBySubject;

    /// <summary>Creates a workspace over an already-built filesystem tree.</summary>
    public Workspace(string name, string rootPath, WorkspaceItem root)
    {
        Name = name ?? throw new ArgumentNullException(nameof(name));
        RootPath = rootPath ?? throw new ArgumentNullException(nameof(rootPath));
        Root = root ?? throw new ArgumentNullException(nameof(root));

        var index = new Dictionary<string, string>(StringComparer.Ordinal);
        IndexFiles(root, index);
        _filesBySubject = index;
    }

    /// <summary>Display name (the folder's own name).</summary>
    public string Name { get; }

    /// <summary>The root folder's full path on disk.</summary>
    public string RootPath { get; }

    /// <summary>The root folder item.</summary>
    public WorkspaceItem Root { get; }

    /// <summary>How many files the workspace contains, across all folders.</summary>
    public int FileCount => _filesBySubject.Count;

    /// <summary>
    /// Resolves the real, original-case path of a source file from a document's identity.
    /// </summary>
    /// <param name="subjectKey">A <see cref="DocumentKey.SubjectKey"/> for a source document.</param>
    /// <returns>The real path, or null if no file in this workspace has that identity.</returns>
    public string? ResolveFile(string subjectKey) =>
        _filesBySubject.TryGetValue(subjectKey, out string? path) ? path : null;

    private static void IndexFiles(WorkspaceItem item, Dictionary<string, string> index)
    {
        if (item.Kind == WorkspaceItemKind.File)
        {
            // Key the index by the SAME identity a source DocumentKey uses, so a lookup by the
            // document's SubjectKey finds the real path regardless of case or separators.
            index[DocumentKey.FunctionSource(item.FullPath).SubjectKey] = item.FullPath;
            return;
        }

        foreach (WorkspaceItem child in item.Children)
        {
            IndexFiles(child, index);
        }
    }
}
