using CanDoIt.TestStudio.Core.Snapshot;

namespace CanDoIt.TestStudio.Core.Projects;

/// <summary>A project the user has opened before, for the Recent list.</summary>
/// <param name="Name">Display name (the file name, typically).</param>
/// <param name="Path">Full path used to re-open it.</param>
public readonly record struct RecentProject(string Name, string Path);

/// <summary>
/// Owns the open/close lifecycle of the current project and the Recent list.
/// </summary>
/// <remarks>
/// Read-only in this phase: it opens a project into an immutable snapshot and closes it.
/// There is no save and no mutation. The <see cref="CurrentChanged"/> event is how the shell
/// and Explorer learn that the open project changed, without polling and without the service
/// knowing who is listening.
/// </remarks>
public interface IProjectService
{
    /// <summary>The currently open project, or null when none is open.</summary>
    ProjectSnapshot? Current { get; }

    /// <summary>Recently opened projects, most recent first.</summary>
    IReadOnlyList<RecentProject> Recent { get; }

    /// <summary>
    /// Opens a project asynchronously, replacing any currently open one on success.
    /// </summary>
    /// <returns>
    /// The load result. On success <see cref="Current"/> is updated and
    /// <see cref="CurrentChanged"/> is raised; on failure the current project is left
    /// unchanged, so a failed open never discards what the user already had open.
    /// </returns>
    Task<SnapshotResult> OpenAsync(
        string projectPath,
        IProgress<SnapshotProgress>? progress,
        CancellationToken cancellationToken);

    /// <summary>Closes the current project, if any. Raises <see cref="CurrentChanged"/>.</summary>
    void Close();

    /// <summary>Raised after <see cref="Current"/> changes (opened or closed).</summary>
    event EventHandler? CurrentChanged;
}
