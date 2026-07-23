using CanDoIt.TestStudio.Core.Theming;

namespace CanDoIt.TestStudio.Core.Settings;

/// <summary>
/// User preferences that survive a session: theme and window placement.
/// </summary>
/// <remarks>
/// <para>
/// A mutable class rather than a record, because System.Text.Json round-trips settable
/// properties without ceremony and this type is written to disk on every change. Every
/// member has a DEFAULT that is valid on its own, so a settings file missing a field - or
/// missing entirely - still produces a usable application.
/// </para>
/// <para>
/// The dock layout is NOT here. It is AvalonDock's own XML, is large, and has its own
/// schema version; mixing it into this file would mean one corrupt byte costs the user
/// their theme and window position too. Stage 6 §13 keeps them separate for that reason.
/// </para>
/// </remarks>
public sealed class UserSettings
{
    /// <summary>Bumped when this shape changes incompatibly. Unknown values fall back to defaults.</summary>
    public int SchemaVersion { get; set; } = CurrentSchemaVersion;

    /// <summary>The current settings schema version.</summary>
    public const int CurrentSchemaVersion = 1;

    /// <summary>Startup theme. Dev-time default is Light for visual review; Stage 5.1 §1's
    /// product default is Dark (see the note in App.xaml).</summary>
    public ThemeVariant Theme { get; set; } = ThemeVariant.Light;

    /// <summary>Window placement. Null means "let the window manager decide" - the correct
    /// behaviour on first run, and the safe fallback if a saved monitor has disappeared.</summary>
    public WindowPlacement? Window { get; set; }

    /// <summary>Recently opened project paths, most recent first. Capped by the service.</summary>
    /// <remarks>
    /// Stored as bare paths rather than richer records so the file stays small and forward-
    /// compatible: the display name is derived from the path when the list is read, so a
    /// renamed file never shows a stale name.
    /// </remarks>
    public List<string> RecentProjects { get; set; } = [];
}

/// <summary>Saved position and size of the shell window.</summary>
public sealed class WindowPlacement
{
    public double Left { get; set; }
    public double Top { get; set; }
    public double Width { get; set; }
    public double Height { get; set; }
    public bool IsMaximized { get; set; }

    /// <summary>
    /// Whether this placement is plausible enough to apply.
    /// </summary>
    /// <remarks>
    /// Guards the multi-monitor failure the Stage 7 audit flagged (U4): a window saved on a
    /// second monitor that is no longer attached restores off-screen, and the user sees a
    /// running application with no visible window. Callers must additionally clamp against
    /// the CURRENT virtual screen; this only rejects values that are nonsense in any setup.
    /// </remarks>
    public bool IsUsable => Width >= 320 && Height >= 240 &&
                            !double.IsNaN(Left) && !double.IsNaN(Top) &&
                            !double.IsInfinity(Left) && !double.IsInfinity(Top);
}
