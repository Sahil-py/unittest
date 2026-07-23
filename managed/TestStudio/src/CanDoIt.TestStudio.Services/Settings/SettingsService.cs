using System.Text.Json;
using CanDoIt.TestStudio.Core.Settings;

namespace CanDoIt.TestStudio.Services.Settings;

/// <summary>
/// Reads and writes <see cref="UserSettings"/> as JSON under a caller-supplied directory.
/// </summary>
/// <remarks>
/// <para>
/// The directory is injected rather than resolved from %APPDATA% internally, so tests can
/// point at a temporary folder. A service that hard-codes its own storage location can only
/// be tested by polluting the developer's real profile.
/// </para>
/// <para>
/// NOTHING HERE THROWS ON A BAD FILE. Settings are a convenience; failing to read them must
/// degrade to defaults, never prevent the application starting. The reason is RETURNED so
/// the shell can tell the user what happened - Stage 6 §13's "corrupt is reported, never
/// silently replaced".
/// </para>
/// </remarks>
public sealed class SettingsService : ISettingsService
{
    private static readonly JsonSerializerOptions SerializerOptions = new()
    {
        WriteIndented = true
    };

    private readonly string _filePath;

    /// <summary>Creates a settings service storing <c>settings.json</c> in <paramref name="directory"/>.</summary>
    public SettingsService(string directory)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(directory);
        _filePath = Path.Combine(directory, "settings.json");
    }

    /// <inheritdoc />
    public UserSettings Current { get; private set; } = new();

    /// <inheritdoc />
    public string? Load()
    {
        if (!File.Exists(_filePath))
        {
            // Absent is the normal first-run case, not a fault. Defaults are already loaded.
            Current = new UserSettings();
            return null;
        }

        try
        {
            string json = File.ReadAllText(_filePath);
            UserSettings? loaded = JsonSerializer.Deserialize<UserSettings>(json, SerializerOptions);

            if (loaded is null)
            {
                Current = new UserSettings();
                return "Settings file was empty; defaults have been applied.";
            }

            if (loaded.SchemaVersion > UserSettings.CurrentSchemaVersion)
            {
                // Written by a NEWER build. Reading it would silently discard fields this
                // version cannot represent, and the next Save would then delete them from
                // disk. Refusing is the conservative choice.
                Current = new UserSettings();
                return $"Settings were written by a newer version " +
                       $"(schema {loaded.SchemaVersion} > {UserSettings.CurrentSchemaVersion}); " +
                       "defaults have been applied and the file left untouched.";
            }

            Current = loaded;
            return null;
        }
        catch (Exception ex) when (ex is JsonException or IOException or UnauthorizedAccessException)
        {
            Current = new UserSettings();
            return $"Settings could not be read ({ex.GetType().Name}: {ex.Message}); " +
                   "defaults have been applied.";
        }
    }

    /// <inheritdoc />
    public void Save()
    {
        try
        {
            Current.SchemaVersion = UserSettings.CurrentSchemaVersion;
            AtomicFile.WriteAllText(_filePath, JsonSerializer.Serialize(Current, SerializerOptions));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            // Losing preferences is annoying; crashing on exit because a folder is
            // read-only is worse. Swallowed deliberately, and only for I/O faults.
        }
    }
}
