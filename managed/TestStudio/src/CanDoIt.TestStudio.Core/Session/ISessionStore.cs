namespace CanDoIt.TestStudio.Core.Session;

/// <summary>Reads and writes the persisted <see cref="SessionState"/>.</summary>
/// <remarks>
/// Best-effort by contract (Commandment 10): a missing, unreadable or corrupt file yields
/// <c>null</c> from <see cref="Load"/> rather than throwing, and <see cref="Save"/> swallows I/O
/// faults. Session state must never block startup or shutdown.
/// </remarks>
public interface ISessionStore
{
    /// <summary>Loads the last session, or null if there is none or it cannot be read.</summary>
    SessionState? Load();

    /// <summary>Writes the session. Failures are swallowed - a session is a convenience, not data.</summary>
    void Save(SessionState state);

    /// <summary>Removes the persisted session, if any.</summary>
    void Clear();
}
