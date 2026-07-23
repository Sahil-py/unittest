using System.Globalization;
using System.Windows.Data;
using System.Windows.Media;

namespace CanDoIt.TestStudio.Theming;

/// <summary>
/// Maps a pane's stable <c>ContentId</c> to its icon geometry.
/// </summary>
/// <remarks>
/// <para>
/// WHY A CONVERTER RATHER THAN A PROPERTY ON THE PANE. This task is presentation only, and
/// the pane ViewModels are frozen. An icon is a purely visual attribute of a pane, so it is
/// resolved in the view layer from the ContentId the pane already exposes, leaving the
/// ViewModels untouched. The mapping is closed and tiny; it lives here rather than in XAML
/// because a converter can look the geometry up from application resources at runtime,
/// which keeps the icon definitions in one place (Icons.xaml).
/// </para>
/// <para>
/// An unknown ContentId yields no icon rather than an exception: a pane that gains no icon
/// is a cosmetic gap, not a crash, and new panes must not have to touch this converter to
/// render at all.
/// </para>
/// </remarks>
public sealed class ContentIdToIconConverter : IValueConverter
{
    /// <summary>Pane ContentId → icon resource key. Closed set, matches the Task 2 panes.</summary>
    private static readonly IReadOnlyDictionary<string, string> IconKeys =
        new Dictionary<string, string>(StringComparer.Ordinal)
        {
            ["pane.explorer"] = "icon.explorer",
            ["pane.properties"] = "icon.properties",
            ["pane.output"] = "icon.output",
            ["pane.results"] = "icon.results",
            ["pane.source"] = "icon.source",
        };

    /// <inheritdoc />
    public object? Convert(object? value, Type targetType, object? parameter, CultureInfo culture)
    {
        if (value is not string contentId ||
            !IconKeys.TryGetValue(contentId, out string? key))
        {
            return null;
        }

        return System.Windows.Application.Current?.TryFindResource(key) as Geometry;
    }

    /// <inheritdoc />
    public object ConvertBack(object? value, Type targetType, object? parameter, CultureInfo culture) =>
        throw new NotSupportedException("Icons are display-only; ContentId is never derived from a geometry.");
}
