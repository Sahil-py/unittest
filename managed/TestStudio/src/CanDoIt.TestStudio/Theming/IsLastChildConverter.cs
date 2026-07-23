using System;
using System.Globalization;
using System.Windows.Controls;
using System.Windows.Data;

namespace CanDoIt.TestStudio.Theming;

/// <summary>
/// True when a tree item is the LAST child of its parent.
/// </summary>
/// <remarks>
/// Classic tree connector lines need this: the vertical line runs the full height of every item
/// except the last, where it stops halfway - at the elbow - so the line does not trail past the
/// final sibling into empty space.
///
/// Bound with <c>RelativeSource Self</c> from the container, since the answer depends on the
/// item's POSITION, which only the container knows. The value is resolved when the container is
/// realised; a tree whose children change in place would need a refresh, which this tree does not
/// do - it rebuilds instead.
/// </remarks>
public sealed class IsLastChildConverter : IValueConverter
{
    public object Convert(object value, Type targetType, object parameter, CultureInfo culture)
    {
        if (value is not TreeViewItem container)
        {
            return false;
        }

        ItemsControl? parent = ItemsControl.ItemsControlFromItemContainer(container);
        if (parent is null || parent.Items.Count == 0)
        {
            return false;
        }

        int index = parent.ItemContainerGenerator.IndexFromContainer(container);

        // -1 means the container is not (yet) generated - under virtualisation that happens while
        // scrolling. Reporting "not last" keeps the full-height line, which is the safe default:
        // an over-drawn line is a cosmetic flaw, a missing one looks like a broken hierarchy.
        return index >= 0 && index == parent.Items.Count - 1;
    }

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture) =>
        throw new NotSupportedException("IsLastChildConverter is one-way.");
}
