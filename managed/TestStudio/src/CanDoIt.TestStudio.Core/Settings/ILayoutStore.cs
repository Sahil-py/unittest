namespace CanDoIt.TestStudio.Core.Settings;

/// <summary>
/// Stores the docking layout as opaque text.
/// </summary>
/// <remarks>
/// <para>
/// OPAQUE IS DELIBERATE. The payload is AvalonDock's own XML. Nothing outside the view
/// layer parses it, so the docking framework could be replaced without touching this
/// contract, its tests, or the settings file.
/// </para>
/// <para>
/// Stage 6 §7 requires that a layout which cannot be applied degrades to the default layout
/// and logs, rather than crashing. A stale layout is a cosmetic problem and must never cost
/// the user their session.
/// </para>
/// </remarks>
public interface ILayoutStore
{
    /// <summary>The stored layout, or null when absent or unusable.</summary>
    string? Load();

    /// <summary>Persists <paramref name="layout"/> atomically. Never throws.</summary>
    void Save(string layout);

    /// <summary>Discards the stored layout, so the next launch uses the default.</summary>
    void Clear();
}
