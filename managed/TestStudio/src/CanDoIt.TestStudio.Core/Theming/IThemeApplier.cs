namespace CanDoIt.TestStudio.Core.Theming;

/// <summary>
/// Applies a colour theme to the running application. Mechanism only - it holds no
/// preference and persists nothing.
/// </summary>
/// <remarks>
/// <para>
/// WHY THIS IS NOT "IThemeService". The Stage 7 audit (finding A3, service explosion)
/// ruled that the theme PREFERENCE is a setting and belongs to <c>ISettingsService</c>
/// alongside the MRU and window state, rather than justifying a service of its own. What
/// genuinely needs a home is the mechanism that swaps the resource dictionary, and that is
/// this type.
/// </para>
/// <para>
/// The split is mechanism versus policy: this interface knows HOW to apply a theme and
/// nothing about WHICH theme the user wants or when they chose it. Settings will own the
/// preference and call this. Keeping them apart means theme application is testable
/// without a settings store, and settings are testable without a live WPF application.
/// </para>
/// </remarks>
public interface IThemeApplier
{
    /// <summary>The theme currently applied.</summary>
    ThemeVariant Current { get; }

    /// <summary>
    /// Applies <paramref name="variant"/>, replacing the colour dictionary in place.
    /// </summary>
    /// <remarks>
    /// Applying the already-current variant is a no-op rather than an error: callers
    /// restoring a persisted preference at startup should not have to check first.
    /// </remarks>
    void Apply(ThemeVariant variant);
}
