using CanDoIt.TestStudio.Core.Projects;
using CanDoIt.TestStudio.Core.Settings;
using CanDoIt.TestStudio.Core.Snapshot;

namespace CanDoIt.TestStudio.Services.Projects;

/// <summary>
/// Default <see cref="IProjectService"/>: opens projects through the snapshot source and
/// maintains the Recent list in user settings.
/// </summary>
/// <remarks>
/// <para>
/// This type orchestrates; it does not know HOW a snapshot is produced. That is the snapshot
/// source's job, injected behind <see cref="IProjectSnapshotSource"/>, which is why the same
/// service drives both the real engine path and the sample/synthetic path unchanged.
/// </para>
/// <para>
/// A failed open is non-destructive: <see cref="Current"/> and the Recent list are only
/// touched on success. Losing the project you already had open because a DIFFERENT open
/// failed would be a nasty surprise, so the failure path deliberately changes nothing.
/// </para>
/// </remarks>
public sealed class ProjectService : IProjectService
{
    /// <summary>Recent list cap. Enough to be useful, small enough to stay scannable.</summary>
    public const int MaxRecent = 10;

    private readonly IProjectSnapshotSource _source;
    private readonly ISettingsService _settings;

    /// <summary>Creates the service.</summary>
    public ProjectService(IProjectSnapshotSource source, ISettingsService settings)
    {
        _source = source ?? throw new ArgumentNullException(nameof(source));
        _settings = settings ?? throw new ArgumentNullException(nameof(settings));
    }

    /// <inheritdoc />
    public ProjectSnapshot? Current { get; private set; }

    /// <inheritdoc />
    public event EventHandler? CurrentChanged;

    /// <inheritdoc />
    public IReadOnlyList<RecentProject> Recent =>
        _settings.Current.RecentProjects
            .Select(path => new RecentProject(DisplayNameOf(path), path))
            .ToList();

    /// <inheritdoc />
    public async Task<SnapshotResult> OpenAsync(
        string projectPath,
        IProgress<SnapshotProgress>? progress,
        CancellationToken cancellationToken)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(projectPath);

        SnapshotResult result = await _source
            .LoadAsync(projectPath, progress, cancellationToken)
            .ConfigureAwait(false);

        if (!result.IsSuccess)
        {
            // Non-destructive: leave Current and Recent untouched on any failure, including
            // cancellation. The caller shows result.Failure; the workspace is unchanged.
            return result;
        }

        Current = result.Snapshot;
        PromoteToRecent(projectPath);
        CurrentChanged?.Invoke(this, EventArgs.Empty);
        return result;
    }

    /// <inheritdoc />
    public void Close()
    {
        if (Current is null)
        {
            return;
        }

        Current = null;
        CurrentChanged?.Invoke(this, EventArgs.Empty);
    }

    /// <summary>Moves a path to the front of the Recent list, de-duplicated and capped.</summary>
    private void PromoteToRecent(string path)
    {
        List<string> recent = _settings.Current.RecentProjects;

        // Case-insensitive de-dup: Windows paths that differ only in case are the same file,
        // and a Recent list with the same project twice is a papercut.
        recent.RemoveAll(p => string.Equals(p, path, StringComparison.OrdinalIgnoreCase));
        recent.Insert(0, path);

        if (recent.Count > MaxRecent)
        {
            recent.RemoveRange(MaxRecent, recent.Count - MaxRecent);
        }

        _settings.Save();
    }

    private static string DisplayNameOf(string path)
    {
        try
        {
            string name = Path.GetFileNameWithoutExtension(path);
            return string.IsNullOrEmpty(name) ? path : name;
        }
        catch (ArgumentException)
        {
            // A stored path with invalid characters should not crash the Recent list.
            return path;
        }
    }
}
