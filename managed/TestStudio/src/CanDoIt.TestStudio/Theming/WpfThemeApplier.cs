using System.Windows;
using CanDoIt.TestStudio.Core.Theming;

namespace CanDoIt.TestStudio.Theming;

/// <summary>
/// Applies a colour theme by replacing the theme resource dictionary on a live
/// <see cref="Application"/>.
/// </summary>
/// <remarks>
/// <para>
/// WHY THIS LIVES IN THE APP PROJECT, NOT SERVICES. It manipulates
/// <see cref="Application.Resources"/>, which is WPF. Services is plain net8.0 precisely
/// so it cannot acquire a WPF dependency; presentation infrastructure that happens to be
/// injectable is still presentation infrastructure and belongs here, behind the
/// <see cref="IThemeApplier"/> contract declared in Core.
/// </para>
/// <para>
/// WHY THE DICTIONARY IS FOUND BY URI RATHER THAN BY INDEX. A fixed index
/// (<c>MergedDictionaries[1]</c>) is correct exactly until someone inserts a dictionary
/// above it, at which point theme switching silently replaces the wrong file - a bug that
/// presents as "spacing changes when I switch theme" and is genuinely hard to trace.
/// Matching on the source path costs a string comparison once per switch and cannot
/// mis-target.
/// </para>
/// </remarks>
public sealed class WpfThemeApplier : IThemeApplier
{
    /// <summary>Marks a merged dictionary as the swappable theme. Must match the file names.</summary>
    private const string ThemeFolderMarker = "Themes/Theme.";

    private readonly Application _application;

    /// <summary>
    /// Creates an applier over the supplied application.
    /// </summary>
    /// <param name="application">
    /// The live application whose resources will be swapped. Injected rather than taken
    /// from <see cref="Application.Current"/> so this type has no ambient dependency and
    /// can be exercised against a throwaway <see cref="Application"/> in a test.
    /// </param>
    /// <param name="initial">
    /// The theme already merged in App.xaml. Passed in rather than inferred, because
    /// inferring it would mean parsing the startup URI to discover something the caller
    /// already knows.
    /// </param>
    public WpfThemeApplier(Application application, ThemeVariant initial = ThemeVariant.Dark)
    {
        _application = application ?? throw new ArgumentNullException(nameof(application));
        Current = initial;
    }

    /// <inheritdoc />
    public ThemeVariant Current { get; private set; }

    /// <inheritdoc />
    public void Apply(ThemeVariant variant)
    {
        // Applying the current theme is a no-op, not an error: startup restores a persisted
        // preference that is usually already the default, and callers should not have to check.
        if (variant == Current)
        {
            return;
        }

        ResourceDictionary replacement = new() { Source = SourceFor(variant) };
        Replace(_application.Resources.MergedDictionaries, replacement);
        Current = variant;
    }

    /// <summary>Resolves the pack URI for a theme's dictionary.</summary>
    private static Uri SourceFor(ThemeVariant variant) =>
        new($"pack://application:,,,/CanDoIt.TestStudio;component/Themes/Theme.{variant}.xaml",
            UriKind.Absolute);

    /// <summary>
    /// Swaps the existing theme dictionary for <paramref name="replacement"/>, preserving
    /// its position so merge order - and therefore resource precedence - is unchanged.
    /// </summary>
    /// <remarks>
    /// If no theme dictionary is found the replacement is appended. That is the safe
    /// failure: a missing theme yields an unstyled-but-running application, whereas
    /// throwing here would take down the shell over a cosmetic problem.
    /// </remarks>
    private static void Replace(
        IList<ResourceDictionary> dictionaries,
        ResourceDictionary replacement)
    {
        for (int i = 0; i < dictionaries.Count; i++)
        {
            string? source = dictionaries[i].Source?.OriginalString;
            if (source is not null &&
                source.Contains(ThemeFolderMarker, StringComparison.OrdinalIgnoreCase))
            {
                dictionaries[i] = replacement;
                return;
            }
        }

        dictionaries.Add(replacement);
    }
}
