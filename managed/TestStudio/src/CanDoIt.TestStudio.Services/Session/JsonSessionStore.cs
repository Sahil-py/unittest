using System.Text.Json;
using CanDoIt.TestStudio.Core.Session;
using CanDoIt.TestStudio.Services.Settings;

namespace CanDoIt.TestStudio.Services.Session;

/// <summary>Stores the session as <c>session.json</c> beside the other user state.</summary>
/// <remarks>
/// Best-effort throughout (Commandment 10). A missing file, malformed JSON, or a version this
/// build does not understand all resolve to "no session" rather than an error - the application
/// starts normally either way. Writes are atomic so a crash mid-save cannot corrupt a prior good
/// session.
/// </remarks>
public sealed class JsonSessionStore : ISessionStore
{
    private static readonly JsonSerializerOptions Options = new() { WriteIndented = true };

    private readonly string _filePath;

    /// <summary>Creates a store writing <c>session.json</c> into <paramref name="directory"/>.</summary>
    public JsonSessionStore(string directory)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(directory);
        _filePath = Path.Combine(directory, "session.json");
    }

    /// <inheritdoc />
    public SessionState? Load()
    {
        try
        {
            if (!File.Exists(_filePath))
            {
                return null;
            }

            string json = File.ReadAllText(_filePath);
            if (string.IsNullOrWhiteSpace(json))
            {
                return null;
            }

            SessionState? state = JsonSerializer.Deserialize<SessionState>(json, Options);

            // A version this build does not recognise is treated as no session. This is the
            // migration seam: a future version can translate instead of discarding.
            if (state is null || state.Version != SessionState.CurrentVersion)
            {
                return null;
            }

            // Guard against a partially-written or hand-edited file with null collections.
            return state.Documents is null
                ? state with { Documents = [] }
                : state;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException)
        {
            // Corrupt or unreadable: ignore it entirely. Startup must not depend on it.
            return null;
        }
    }

    /// <inheritdoc />
    public void Save(SessionState state)
    {
        ArgumentNullException.ThrowIfNull(state);

        try
        {
            AtomicFile.WriteAllText(_filePath, JsonSerializer.Serialize(state, Options));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
        }
    }

    /// <inheritdoc />
    public void Clear()
    {
        try
        {
            if (File.Exists(_filePath))
            {
                File.Delete(_filePath);
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
        }
    }
}
