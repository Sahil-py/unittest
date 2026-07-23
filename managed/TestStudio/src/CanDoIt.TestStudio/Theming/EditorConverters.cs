using System;
using System.Globalization;
using System.Windows;
using System.Windows.Data;

namespace CanDoIt.TestStudio.Theming;

/// <summary>
/// Turns a pixel indent (a <see cref="double"/>) into a left <see cref="Thickness"/>.
/// </summary>
/// <remarks>
/// The parameter row carries its indent as a plain number because its assembly is net8.0 and has no
/// reference to WPF's <see cref="Thickness"/>. Converting here keeps that layer seam intact rather
/// than pulling a windowing type down into the view models.
/// </remarks>
public sealed class IndentToMarginConverter : IValueConverter
{
    public object Convert(object value, Type targetType, object parameter, CultureInfo culture) =>
        value is double d ? new Thickness(d, 0, 0, 0) : new Thickness(0);

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture) =>
        throw new NotSupportedException();
}

/// <summary>
/// Collapses an element when a count is zero, shows it otherwise.
/// </summary>
/// <remarks>
/// A section with no items should take no space - an empty "Requirements" heading over a blank gap
/// reads as a missing feature rather than an absent list.
/// </remarks>
public sealed class CountToVisibilityConverter : IValueConverter
{
    public object Convert(object value, Type targetType, object parameter, CultureInfo culture) =>
        value is int n && n > 0 ? Visibility.Visible : Visibility.Collapsed;

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture) =>
        throw new NotSupportedException();
}
