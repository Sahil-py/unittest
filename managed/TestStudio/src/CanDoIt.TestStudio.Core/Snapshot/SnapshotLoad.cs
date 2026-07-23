namespace CanDoIt.TestStudio.Core.Snapshot;

/// <summary>Why a snapshot load did not produce a project.</summary>
/// <remarks>
/// These are EXPECTED failures, each with a tailored, polished UX (Stage 7 task: "no message
/// boxes for expected failures"). Modelling them as a closed enum - rather than exceptions -
/// forces every call site to handle each case and keeps control flow explicit.
/// </remarks>
public enum SnapshotFailureKind
{
    /// <summary>The project path does not exist or could not be opened.</summary>
    NotFound,

    /// <summary>The project was written by a newer, incompatible engine (Stage 7.1 versioning).</summary>
    UnsupportedVersion,

    /// <summary>The snapshot data was malformed and could not be decoded.</summary>
    Corrupted,

    /// <summary>The native engine is not available in this build.</summary>
    EngineUnavailable,

    /// <summary>The engine is present but does not expose the snapshot capability (Stage 7.1 Phase 0a).</summary>
    CapabilityUnavailable,

    /// <summary>The user cancelled the load.</summary>
    Cancelled
}

/// <summary>A snapshot load failure: its kind and a human-readable, already-polished reason.</summary>
public sealed record SnapshotFailure(SnapshotFailureKind Kind, string Message);

/// <summary>
/// The result of attempting to load a snapshot: either a project or a typed failure.
/// </summary>
/// <remarks>
/// A discriminated result rather than "return null / throw": the caller must inspect
/// <see cref="IsSuccess"/>, and a failure always carries a reason ready to show the user. No
/// expected failure travels as an exception, which keeps the load path allocation-light and
/// the error UX uniform.
/// </remarks>
public sealed class SnapshotResult
{
    private SnapshotResult(ProjectSnapshot? snapshot, SnapshotFailure? failure)
    {
        Snapshot = snapshot;
        Failure = failure;
    }

    /// <summary>The loaded project, or null on failure.</summary>
    public ProjectSnapshot? Snapshot { get; }

    /// <summary>The failure, or null on success.</summary>
    public SnapshotFailure? Failure { get; }

    /// <summary>Whether a project was produced.</summary>
    public bool IsSuccess => Snapshot is not null;

    /// <summary>Creates a successful result.</summary>
    public static SnapshotResult Success(ProjectSnapshot snapshot) =>
        new(snapshot ?? throw new ArgumentNullException(nameof(snapshot)), null);

    /// <summary>Creates a failed result with a reason.</summary>
    public static SnapshotResult Fail(SnapshotFailureKind kind, string message) =>
        new(null, new SnapshotFailure(kind, message));
}

/// <summary>Progress during a snapshot load, for the UI's progress affordance.</summary>
/// <param name="Phase">What is happening, e.g. "Reading units".</param>
/// <param name="Completed">Work done so far.</param>
/// <param name="Total">Total work, or 0 when indeterminate.</param>
public readonly record struct SnapshotProgress(string Phase, int Completed, int Total);

/// <summary>
/// Produces a read-only <see cref="ProjectSnapshot"/> for a project path.
/// </summary>
/// <remarks>
/// <para>
/// THE SEAM between the application and however a snapshot is obtained. The production
/// implementation goes through the engine gateway and the ABI snapshot API; a synthetic
/// implementation backs tests and the labelled sample project. Everything above this seam -
/// the project service, the Explorer, the Properties pane - is identical regardless of
/// source, which is what lets the whole feature be built and tested before the Phase 0a
/// native exports exist.
/// </para>
/// <para>
/// Loading is asynchronous and cancellable from the outset (Commandment 13), so a large
/// project never blocks the UI thread and the user can always abandon a slow load.
/// </para>
/// </remarks>
public interface IProjectSnapshotSource
{
    /// <summary>Loads a snapshot for <paramref name="projectPath"/>.</summary>
    /// <param name="projectPath">The project to open.</param>
    /// <param name="progress">Optional progress receiver, invoked off the UI thread.</param>
    /// <param name="cancellationToken">Cancels the load; surfaces as a Cancelled failure.</param>
    Task<SnapshotResult> LoadAsync(
        string projectPath,
        IProgress<SnapshotProgress>? progress,
        CancellationToken cancellationToken);
}
