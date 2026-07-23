namespace CanDoIt.TestStudio.Core.Workspace;

/// <summary>The outcome of opening a workspace: success carries the model, failure carries why.</summary>
/// <remarks>
/// A typed result, not an exception (Standard S11): an unreadable or missing folder is an
/// expected outcome the caller reports, not a fault. A failed open leaves the current workspace
/// untouched.
/// </remarks>
public sealed record WorkspaceOpenResult(bool IsSuccess, Workspace? Workspace, string? Error)
{
    /// <summary>A successful open.</summary>
    public static WorkspaceOpenResult Success(Workspace workspace) => new(true, workspace, null);

    /// <summary>A failed open, with a human-readable reason.</summary>
    public static WorkspaceOpenResult Failure(string error) => new(false, null, error);
}

/// <summary>
/// Owns the open/close lifecycle of the current filesystem workspace.
/// </summary>
/// <remarks>
/// WPF-free by design (net8.0). It opens a folder into an immutable <see cref="Workspace"/> and
/// exposes it; the Explorer and anything else observe <see cref="CurrentChanged"/> rather than
/// polling. It parses no source and calls no engine (M3): it represents the filesystem only.
/// </remarks>
public interface IWorkspaceService
{
    /// <summary>The currently open workspace, or null when none is open.</summary>
    Workspace? Current { get; }

    /// <summary>
    /// Opens <paramref name="folderPath"/> as the workspace, replacing any open one on success.
    /// </summary>
    /// <returns>
    /// The result. On success <see cref="Current"/> is updated and <see cref="CurrentChanged"/>
    /// is raised; on failure the current workspace is left unchanged.
    /// </returns>
    WorkspaceOpenResult Open(string folderPath);

    /// <summary>Closes the current workspace, if any. Raises <see cref="CurrentChanged"/>.</summary>
    void Close();

    /// <summary>Raised after <see cref="Current"/> changes (opened or closed).</summary>
    event EventHandler? CurrentChanged;
}
