namespace CanDoIt.TestStudio.Core.Engine;

/// <summary>One traced crossing of the engine boundary.</summary>
/// <remarks>
/// Written for EVERY request, successful or not. Two audiences: an engineer diagnosing why the
/// engine behaved unexpectedly, and - later - a certification reader who needs evidence of which
/// engine version produced which artefact. That second audience is why the ABI version is
/// recorded per operation rather than once per session.
/// </remarks>
/// <param name="Timestamp">When the request finished.</param>
/// <param name="CorrelationId">Matches the <see cref="EngineResult{T}.CorrelationId"/> returned.</param>
/// <param name="Operation">Stable operation name, e.g. <c>engine.profiles</c>.</param>
/// <param name="Parameters">Caller-supplied arguments, already safe to display.</param>
/// <param name="Duration">Wall-clock time on the engine thread.</param>
/// <param name="Outcome">How it finished.</param>
/// <param name="Message">Reason on failure; empty on success.</param>
/// <param name="AbiVersion">The engine contract in force, or empty when unknown.</param>
public readonly record struct EngineOperationRecord(
    DateTimeOffset Timestamp,
    Guid CorrelationId,
    string Operation,
    string Parameters,
    TimeSpan Duration,
    EngineOutcome Outcome,
    string Message,
    string AbiVersion);

/// <summary>
/// The record of every engine request made this session.
/// </summary>
/// <remarks>
/// Gateway infrastructure, not a debugging utility: the gateway writes to it on every request,
/// so no operation can cross the boundary untraced. Kept in memory for a live console and
/// appended to a session file so a support engineer can read it after the fact.
/// </remarks>
public interface IOperationLog
{
    /// <summary>The most recent operations, oldest first. Bounded - old entries are dropped.</summary>
    IReadOnlyList<EngineOperationRecord> Recent { get; }

    /// <summary>Records one completed operation.</summary>
    /// <remarks>Called from the engine thread; implementations must be thread-safe.</remarks>
    void Record(EngineOperationRecord record);

    /// <summary>Raised after <see cref="Recent"/> changes. May arrive on any thread.</summary>
    event EventHandler<EngineOperationRecord>? Recorded;
}
