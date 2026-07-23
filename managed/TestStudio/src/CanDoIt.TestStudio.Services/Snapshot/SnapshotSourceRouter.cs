using CanDoIt.TestStudio.Core.Snapshot;

namespace CanDoIt.TestStudio.Services.Snapshot;

/// <summary>
/// Routes a load to the right snapshot source: the built-in sample, or the engine.
/// </summary>
/// <remarks>
/// <para>
/// This is what lets the labelled sample project flow through the EXACT SAME open path as a
/// real project - the same <see cref="IProjectService"/>, the same Recent list, the same
/// Explorer rebuild - while keeping the two data sources cleanly separate. The router picks
/// the synthetic source for the sample sentinel path and the engine source for everything
/// else, so nothing above this class needs to know there are two.
/// </para>
/// <para>
/// The sample is honest, not a fake engine: <see cref="SamplePath"/> is a distinct sentinel,
/// and only that exact path is served synthetically. A real project path always goes to the
/// engine source, which today reports the snapshot capability as unavailable (Stage 7.1
/// Phase 0a).
/// </para>
/// </remarks>
public sealed class SnapshotSourceRouter : IProjectSnapshotSource
{
    /// <summary>The sentinel path that opens the built-in sample project.</summary>
    public const string SamplePath = "sample://project";

    private readonly IProjectSnapshotSource _engine;
    private readonly IProjectSnapshotSource _sample;

    /// <summary>Creates a router over the engine and sample sources.</summary>
    public SnapshotSourceRouter(IProjectSnapshotSource engine, IProjectSnapshotSource sample)
    {
        _engine = engine ?? throw new ArgumentNullException(nameof(engine));
        _sample = sample ?? throw new ArgumentNullException(nameof(sample));
    }

    /// <inheritdoc />
    public Task<SnapshotResult> LoadAsync(
        string projectPath,
        IProgress<SnapshotProgress>? progress,
        CancellationToken cancellationToken)
    {
        IProjectSnapshotSource source =
            string.Equals(projectPath, SamplePath, StringComparison.Ordinal) ? _sample : _engine;

        return source.LoadAsync(projectPath, progress, cancellationToken);
    }
}
