using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Input;

namespace CanDoIt.TestStudio.Views;

/// <summary>
/// Selects the Project Explorer row under the cursor on right-click, so the context menu acts on it.
/// </summary>
/// <remarks>
/// <para>
/// A pure view concern, attached in XAML so no window code-behind is involved.
/// </para>
/// <para>
/// OPENING IS DELIBERATELY NOT A GESTURE HERE. Double-click and Enter used to activate the selected
/// row (opening the Test Case Editor for a test, the source for a file); both were removed by
/// request so that opening happens only through the context menu's explicit Open command. That
/// leaves ONE way to open a document, which is also the one that names what it will do - a
/// double-click that silently opens something is easy to trigger by accident while navigating a
/// tree.
/// </para>
/// <para>
/// The right-click selection below MUST stay: without it the menu would act on the previous
/// selection, which is the whole reason it exists.
/// </para>
/// </remarks>
public static class ExplorerActivationBehavior
{
    /// <summary>Attach to a <see cref="TreeView"/> to wire activation gestures.</summary>
    public static readonly DependencyProperty IsEnabledProperty =
        DependencyProperty.RegisterAttached(
            "IsEnabled", typeof(bool), typeof(ExplorerActivationBehavior),
            new PropertyMetadata(false, OnIsEnabledChanged));

    /// <summary>Gets the attached flag.</summary>
    public static bool GetIsEnabled(DependencyObject obj) => (bool)obj.GetValue(IsEnabledProperty);

    /// <summary>Sets the attached flag.</summary>
    public static void SetIsEnabled(DependencyObject obj, bool value) => obj.SetValue(IsEnabledProperty, value);

    private static void OnIsEnabledChanged(DependencyObject d, DependencyPropertyChangedEventArgs e)
    {
        if (d is not TreeView tree)
        {
            return;
        }

        if ((bool)e.NewValue)
        {
            tree.PreviewMouseRightButtonDown += OnRightButtonDown;
        }
        else
        {
            tree.PreviewMouseRightButtonDown -= OnRightButtonDown;
        }
    }

    /// <summary>
    /// Selects the node under the cursor BEFORE the context menu opens.
    /// </summary>
    /// <remarks>
    /// WPF does not select a TreeViewItem on right-click. Without this the menu would act on
    /// whatever was selected previously - so right-clicking one function and choosing Generate
    /// would generate for a different one. Silent, plausible, and wrong, which is the worst kind
    /// of bug for a tool whose output is evidence.
    /// </remarks>
    private static void OnRightButtonDown(object sender, MouseButtonEventArgs e)
    {
        if (e.OriginalSource is not DependencyObject source)
        {
            return;
        }

        // Walk up from whatever was hit (a TextBlock, a Path) to its owning item.
        while (source is not null and not TreeViewItem)
        {
            source = VisualTreeHelper.GetParent(source);
        }

        if (source is TreeViewItem item)
        {
            item.IsSelected = true;
            // Not marked handled: the item still needs its normal focus behaviour, and the menu
            // opens from the TreeView afterwards.
        }
    }

}
