using System.Globalization;
using System.Windows.Data;

namespace CanDoIt.TestStudio.Theming;

/// <summary>Returns null for a null/empty/whitespace string, otherwise the string unchanged.</summary>
/// <remarks>
/// Used for tooltips: an empty Description must yield a null ToolTip so WPF shows nothing,
/// rather than a blank tooltip popup. Available commands have no reason to explain, so their
/// tooltip should simply not appear.
/// </remarks>
public sealed class EmptyStringToNullConverter : IValueConverter
{
    /// <inheritdoc />
    public object? Convert(object? value, Type targetType, object? parameter, CultureInfo culture) =>
        value is string s && !string.IsNullOrWhiteSpace(s) ? s : null;

    /// <inheritdoc />
    public object ConvertBack(object? value, Type targetType, object? parameter, CultureInfo culture) =>
        throw new NotSupportedException();
}

/// <summary>True when the value is non-null. Used to make pane entries checkable.</summary>
public sealed class NotNullConverter : System.Windows.Data.IValueConverter
{
    /// <inheritdoc />
    public object Convert(object? value, Type targetType, object? parameter, System.Globalization.CultureInfo culture) =>
        value is not null;

    /// <inheritdoc />
    public object ConvertBack(object? value, Type targetType, object? parameter, System.Globalization.CultureInfo culture) =>
        throw new NotSupportedException();
}
