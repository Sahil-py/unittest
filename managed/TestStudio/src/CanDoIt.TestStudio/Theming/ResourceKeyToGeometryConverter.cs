using System.Globalization;
using System.Windows.Data;
using System.Windows.Media;

namespace CanDoIt.TestStudio.Theming;

/// <summary>
/// Resolves a resource-key string (e.g. "icon.project") to its <see cref="Geometry"/>.
/// </summary>
/// <remarks>
/// Lets a ViewModel carry an icon as a stable key rather than a WPF geometry, keeping the
/// ViewModels layer free of WPF types (Commandment 1) while the view still renders the right
/// icon. An unknown key yields null - a missing icon is cosmetic, never a crash.
/// </remarks>
public sealed class ResourceKeyToGeometryConverter : IValueConverter
{
    /// <inheritdoc />
    public object? Convert(object? value, Type targetType, object? parameter, CultureInfo culture) =>
        value is string key
            ? System.Windows.Application.Current?.TryFindResource(key) as Geometry
            : null;

    /// <inheritdoc />
    public object ConvertBack(object? value, Type targetType, object? parameter, CultureInfo culture) =>
        throw new NotSupportedException("Icon keys are display-only.");
}
