namespace CanDoIt.TestStudio.Core.Engine;

/// <summary>How an engine request finished.</summary>
/// <remarks>
/// Deliberately small and closed. Every gateway operation reports one of these, so a caller
/// handles the same five outcomes everywhere rather than learning a per-operation vocabulary.
/// </remarks>
public enum EngineOutcome
{
    /// <summary>The request completed and <c>Value</c> is meaningful.</summary>
    Ok,

    /// <summary>The caller cancelled before the request began. Nothing was executed.</summary>
    Cancelled,

    /// <summary>
    /// The engine could not be reached at all - the native library is missing or unloadable.
    /// </summary>
    Unavailable,

    /// <summary>The engine is present but speaks a contract this build cannot use.</summary>
    VersionMismatch,

    /// <summary>The engine was reached and the call failed. <c>Message</c> says why.</summary>
    Failed,
}

/// <summary>
/// The result of one engine request: outcome, value, and the facts needed to trace it.
/// </summary>
/// <remarks>
/// <para>
/// THE SINGLE REQUEST/RESPONSE SHAPE for every gateway operation, present and future. It exists
/// so operations cannot each invent their own conventions for reporting failure, timing and
/// identity - the inconsistency that makes a large integration surface unreadable.
/// </para>
/// <para>
/// Failure is a VALUE, not an exception: an unreachable engine or a rejected call is an expected
/// outcome the UI must present calmly, not a fault that unwinds the stack (Standard S11).
/// </para>
/// </remarks>
/// <param name="Outcome">How the request finished.</param>
/// <param name="Value">The payload on success; default otherwise.</param>
/// <param name="Message">Human-readable reason, empty on success.</param>
/// <param name="CorrelationId">Ties this result to its entry in the operation log.</param>
/// <param name="Duration">Wall-clock time the request occupied the engine thread.</param>
public readonly record struct EngineResult<T>(
    EngineOutcome Outcome,
    T? Value,
    string Message,
    Guid CorrelationId,
    TimeSpan Duration)
{
    /// <summary>Whether the request succeeded and <see cref="Value"/> may be read.</summary>
    public bool IsSuccess => Outcome == EngineOutcome.Ok;

    /// <summary>A successful result.</summary>
    public static EngineResult<T> Ok(T value, Guid correlationId, TimeSpan duration) =>
        new(EngineOutcome.Ok, value, string.Empty, correlationId, duration);

    /// <summary>A failed result of any non-success outcome.</summary>
    public static EngineResult<T> Failure(
        EngineOutcome outcome, string message, Guid correlationId, TimeSpan duration) =>
        new(outcome, default, message, correlationId, duration);
}
