namespace CanDoIt.TestStudio.Core.Settings;

/// <summary>
/// Loads and saves <see cref="UserSettings"/>, and owns the theme preference.
/// </summary>
/// <remarks>
/// The Stage 7 audit (A3, service explosion) folded the theme SERVICE into settings: the
/// theme is a preference like any other, while the mechanism that applies it is
/// <c>IThemeApplier</c>. This interface therefore owns WHICH theme; the applier owns HOW.
/// </remarks>
public interface ISettingsService
{
    /// <summary>The current settings. Never null - a failed load yields defaults.</summary>
    UserSettings Current { get; }

    /// <summary>
    /// Reads settings from disk, replacing <see cref="Current"/>.
    /// </summary>
    /// <returns>
    /// Null on success, or a human-readable reason the stored settings could not be used.
    /// A corrupt file is REPORTED and replaced with defaults, never silently swallowed:
    /// silence here means the user's preferences vanish with no explanation.
    /// </returns>
    string? Load();

    /// <summary>Writes <see cref="Current"/> to disk atomically. Never throws.</summary>
    void Save();
}
