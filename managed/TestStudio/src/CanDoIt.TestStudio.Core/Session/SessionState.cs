namespace CanDoIt.TestStudio.Core.Session;

/// <summary>A document's identity, in a form safe to persist to JSON.</summary>
/// <remarks>
/// A plain data mirror of <c>DocumentKey</c>: no WPF, no behaviour, just the identity triple.
/// The mapping to and from <c>DocumentKey</c> lives in the coordinator, so this stays a pure DTO.
/// </remarks>
public sealed record PersistedDocumentKey(string Kind, string Subject, int ViewIndex);

/// <summary>
/// The persisted working session: enough to reopen where the user left off, and nothing more.
/// </summary>
/// <remarks>
/// Deliberately minimal (M2-Persistence): the workspace folder, which documents were open, and
/// which was active. No cursor, scroll, selection, undo, diagnostics or search state - those are
/// transient UI state, not session state. Everything here is rebuilt by calling public service
/// APIs, never by reconstructing internal state.
/// </remarks>
public sealed record SessionState(
    int Version,
    string? WorkspacePath,
    IReadOnlyList<PersistedDocumentKey> Documents,
    PersistedDocumentKey? Active)
{
    /// <summary>The current schema version. Bump when the shape changes incompatibly.</summary>
    public const int CurrentVersion = 1;

    /// <summary>An empty session - nothing to restore.</summary>
    public static SessionState Empty { get; } = new(CurrentVersion, null, [], null);
}
