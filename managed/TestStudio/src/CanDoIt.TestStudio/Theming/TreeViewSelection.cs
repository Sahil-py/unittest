using System.Windows;
using System.Windows.Controls;

namespace CanDoIt.TestStudio.Theming;

/// <summary>
/// Makes <see cref="TreeView.SelectedItem"/> bindable.
/// </summary>
/// <remarks>
/// WPF exposes TreeView.SelectedItem as READ-ONLY, so a view model cannot bind to it the way it can
/// to <c>ListBox.SelectedItem</c>. The usual answers are a behaviours package or an
/// IsSelected-per-node style; this is the third and smallest: one attached property that copies the
/// selection out on change.
///
/// A package dependency for a single event would be a poor trade, and per-node IsSelected would
/// require the tree's items to be view models we own - they are engine records, deliberately.
/// </remarks>
public static class TreeViewSelection
{
    public static readonly DependencyProperty SelectedItemProperty =
        DependencyProperty.RegisterAttached(
            "SelectedItem",
            typeof(object),
            typeof(TreeViewSelection),
            new FrameworkPropertyMetadata(
                null,
                FrameworkPropertyMetadataOptions.BindsTwoWayByDefault,
                OnSelectedItemChanged));

    public static object? GetSelectedItem(DependencyObject element) =>
        element?.GetValue(SelectedItemProperty);

    public static void SetSelectedItem(DependencyObject element, object? value) =>
        element?.SetValue(SelectedItemProperty, value);

    private static void OnSelectedItemChanged(DependencyObject d, DependencyPropertyChangedEventArgs e)
    {
        if (d is not TreeView tree)
        {
            return;
        }

        // Attach once. Re-subscribing on every value change would fire the handler N times per
        // selection and, worse, keep the tree alive through the delegate.
        tree.SelectedItemChanged -= OnTreeSelectionChanged;
        tree.SelectedItemChanged += OnTreeSelectionChanged;
    }

    private static void OnTreeSelectionChanged(object sender, RoutedPropertyChangedEventArgs<object> e)
    {
        if (sender is TreeView tree)
        {
            SetSelectedItem(tree, e.NewValue);
        }
    }
}
