using CanDoIt.TestStudio.Core.Snapshot;

namespace CanDoIt.TestStudio.Services.Snapshot;

/// <summary>
/// The production snapshot source: obtains a project snapshot from the native engine.
/// </summary>
/// <remarks>
/// <para>
/// HONEST ABOUT THE STATE OF THE ABI. Stage 7.1 specifies the snapshot exports
/// (<c>cdi_project_read_tests</c>, <c>cdi_engine_get_capabilities</c>) as Phase 0a work that
/// is NOT yet implemented in the native engine. Until it is, this source performs capability
/// discovery and reports <see cref="SnapshotFailureKind.CapabilityUnavailable"/> with a
/// precise reason - exactly as the Phase 1 gateway reports Run/History as unavailable rather
/// than faking them.
/// </para>
/// <para>
/// This is the correct seam for that work: when the native exports land, only this class
/// changes - it decodes the flat snapshot buffer into the immutable model. The Explorer, the
/// project service and every test above this line are already written against the real
/// contract and need no change.
/// </para>
/// <para>
/// The UI must never read the engine's project JSON directly (Stage 7.1 §3); routing all
/// project structure through this source is how that rule is kept - there is simply no other
/// path from a project file to a snapshot.
/// </para>
/// </remarks>
public sealed class EngineProjectSnapshotSource : IProjectSnapshotSource
{
    /// <summary>Whether the native engine exposes the snapshot capability in this build.</summary>
    /// <remarks>
    /// A field rather than a live probe for now, because the capability-discovery export does
    /// not exist to probe. When it does, this becomes a call to
    /// <c>cdi_engine_get_capabilities</c> checking <c>CDI_CAP_TEST_READ_SNAPSHOT</c>.
    /// </remarks>
    private readonly bool _snapshotCapabilityAvailable;

    /// <summary>Creates the source. Capability defaults to unavailable (Phase 0a not built).</summary>
    public EngineProjectSnapshotSource(bool snapshotCapabilityAvailable = false)
    {
        _snapshotCapabilityAvailable = snapshotCapabilityAvailable;
    }

    /// <inheritdoc />
    public Task<SnapshotResult> LoadAsync(
        string projectPath,
        IProgress<SnapshotProgress>? progress,
        CancellationToken cancellationToken)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(projectPath);

        if (cancellationToken.IsCancellationRequested)
        {
            return Task.FromResult(SnapshotResult.Fail(
                SnapshotFailureKind.Cancelled, "The load was cancelled."));
        }

        if (!_snapshotCapabilityAvailable)
        {
            // The whole point of capability discovery (Stage 7.1 §11): ask, don't assume, and
            // when the answer is no, say WHY so the user is not left guessing.
            return Task.FromResult(SnapshotResult.Fail(
                SnapshotFailureKind.CapabilityUnavailable,
                "This engine build does not expose the project snapshot API "
                + "(Stage 7.1 Phase 0a). Open the sample project to explore the UI, or "
                + "rebuild the engine with the snapshot exports enabled."));
        }

        // When Phase 0a lands: call cdi_project_read_tests, decode the flat buffer per
        // Stage 7.1 §4, and return SnapshotResult.Success. Deliberately not stubbed with fake
        // data - a snapshot source that invents structure would defeat its own purpose.
        throw new NotImplementedException(
            "Snapshot decoding is implemented when the Phase 0a native exports exist.");
    }
}
