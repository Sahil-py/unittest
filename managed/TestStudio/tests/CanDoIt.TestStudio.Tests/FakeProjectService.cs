using CanDoIt.TestStudio.Core.Projects;
using CanDoIt.TestStudio.Core.Snapshot;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// A hand-written <see cref="IProjectService"/> for ViewModel tests.
/// </summary>
/// <remarks>
/// Lets a test set the current project directly and raise <c>CurrentChanged</c>, so the
/// Explorer and Properties panes can be exercised without a real load. Kept trivial on
/// purpose - the real service is tested separately against the synthetic source.
/// </remarks>
internal sealed class FakeProjectService : IProjectService
{
    public ProjectSnapshot? Current { get; private set; }

    public IReadOnlyList<RecentProject> Recent { get; } = [];

    public event EventHandler? CurrentChanged;

    /// <summary>Sets the current project and notifies, mimicking a completed open.</summary>
    public void SetCurrent(ProjectSnapshot? snapshot)
    {
        Current = snapshot;
        CurrentChanged?.Invoke(this, EventArgs.Empty);
    }

    public Task<SnapshotResult> OpenAsync(
        string projectPath, IProgress<SnapshotProgress>? progress, CancellationToken cancellationToken)
    {
        // Not exercised by ViewModel tests; the real ProjectService covers the open path.
        throw new NotSupportedException("Use SetCurrent in ViewModel tests.");
    }

    public void Close() => SetCurrent(null);
}
