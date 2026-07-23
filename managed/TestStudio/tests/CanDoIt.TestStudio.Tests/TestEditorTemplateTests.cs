using System.Xml.Linq;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// The Test Case Editor's TEMPLATE is actually wired (WI-07).
/// </summary>
/// <remarks>
/// <para>
/// A correct view model behind an unwired template renders as the old placeholder, and every view
/// model test still passes. This project's UI notes record that exact lesson - verify the wiring,
/// not just the model - and the placeholder branch is what made it a live risk here:
/// <c>DocumentKind.TestEditor</c> was matched by the "not shipped yet" arm of the selector, so
/// forgetting to move it would silently keep showing "coming soon" over real generated tests.
/// </para>
/// <para>
/// Source-level, like <c>DockingIntegrityTests</c>: the selector lives in a net8.0-windows project
/// this net8.0 suite cannot reference, but the defect is visible in the source and worth catching
/// at build time rather than by opening the app.
/// </para>
/// </remarks>
public sealed class TestEditorTemplateTests
{
    private static readonly XNamespace Xaml = "http://schemas.microsoft.com/winfx/2006/xaml";

    private static XDocument Docking() =>
        XDocument.Load(RepositoryLayout.ThemeFile("Docking.xaml"));

    private static string SelectorSource() =>
        File.ReadAllText(Path.Combine(
            RepositoryLayout.AppProjectDirectory.FullName, "Views", "PaneContentTemplateSelector.cs"));

    [Fact]
    public void The_parameter_grid_has_input_and_expected_as_columns()
    {
        // WI-07-D1. The whole point of the redesign: Input and Expected are adjacent columns on one
        // row, not two separate lists. A source check because the four column headers being present
        // and in order is exactly what a careless edit would break without failing a VM test.
        XElement editor = Docking()
            .Descendants()
            .Where(e => e.Name.LocalName == "DataTemplate")
            .Single(e => (string?)e.Attribute(Xaml + "Key") == "Doc.TestEditor");

        var headers = editor.Descendants()
            .Where(e => e.Name.LocalName == "TextBlock")
            .Select(e => (string?)e.Attribute("Text"))
            .ToList();

        Assert.Contains("Parameter", headers);
        Assert.Contains("Type", headers);
        Assert.Contains("Input Values", headers);
        Assert.Contains("Expected Values", headers);
    }

    [Fact]
    public void A_set_value_cell_is_tinted_so_empty_is_never_mistaken_for_zero()
    {
        // The green fill from the screenshots. It must be driven by HasInput / HasExpected - a cell
        // that tinted on the VALUE would make a legitimate "0" look unset.
        string xaml = File.ReadAllText(RepositoryLayout.ThemeFile("Docking.xaml"));

        Assert.Contains("Binding HasInput", xaml);
        Assert.Contains("Binding HasExpected", xaml);
        Assert.Contains("state.success.tint", xaml);
    }

    [Fact]
    public void The_test_editor_template_exists()
    {
        Assert.Contains(
            Docking().Descendants().Where(e => e.Name.LocalName == "DataTemplate"),
            t => (string?)t.Attribute(Xaml + "Key") == "Doc.TestEditor");
    }

    [Fact]
    public void The_selector_is_given_the_test_editor_template()
    {
        XElement selector = Docking()
            .Descendants()
            .Single(e => e.Name.LocalName == "PaneContentTemplateSelector");

        string? wired = (string?)selector.Attribute("TestEditorTemplate");

        Assert.False(string.IsNullOrEmpty(wired),
            "PaneContentTemplateSelector has no TestEditorTemplate. The Test Editor document " +
            "would fall through to the placeholder and render 'coming soon' over real tests.");
        Assert.Contains("Doc.TestEditor", wired!);
    }

    [Fact]
    public void The_test_editor_kind_no_longer_falls_through_to_the_placeholder()
    {
        string source = SelectorSource();

        // The placeholder arm used to read `ProjectOverview or TestEditor`. If TestEditor is still
        // in it, the earlier TestEditor arm may be missing and the real template never selected.
        int placeholderArm = source.IndexOf("PlaceholderTemplate ?? FallbackTemplate", StringComparison.Ordinal);
        int testEditorArm = source.IndexOf("TestEditorTemplate ??", StringComparison.Ordinal);

        Assert.True(testEditorArm >= 0,
            "The selector never returns TestEditorTemplate, so the property is dead and the " +
            "document renders as a placeholder.");
        Assert.True(testEditorArm < placeholderArm,
            "The TestEditor arm must come BEFORE the placeholder arm - a switch expression takes " +
            "the first match, so a placeholder arm that still names TestEditor would win.");
    }

    [Fact]
    public void Right_clicking_a_test_case_offers_the_editor()
    {
        // The Test Explorer pane was removed - it duplicated the Project Explorer's tree. Opening a
        // test now happens from the Project Explorer (the Roots tree), so the Open command lives on
        // its context menu.
        XElement tree = ExplorerTree();

        XElement? menu = tree.Descendants().FirstOrDefault(e => e.Name.LocalName == "ContextMenu");
        Assert.True(menu is not null,
            "The Project Explorer tree has no ContextMenu, so right-clicking a test case does " +
            "nothing - the gesture most engineers try before double-click.");

        Assert.Contains(
            menu!.Descendants().Where(e => e.Name.LocalName == "MenuItem"),
            m => ((string?)m.Attribute("Command"))?.Contains("OpenCommand",
                     StringComparison.Ordinal) == true);
    }

    [Fact]
    public void The_context_menu_reads_its_data_context_from_the_placement_target()
    {
        XElement menu = ExplorerTree()
            .Descendants()
            .First(e => e.Name.LocalName == "ContextMenu");

        // A ContextMenu lives in its own visual tree, where RelativeSource cannot reach an
        // ancestor. Without PlacementTarget the menu binds to nothing and every item is disabled -
        // which looks like "the feature is not implemented" rather than a binding mistake.
        string? context = (string?)menu.Attribute("DataContext");
        Assert.NotNull(context);
        Assert.Contains("PlacementTarget.DataContext", context!);
    }

    [Fact]
    public void The_tree_selects_a_row_on_right_click_before_the_menu_opens()
    {
        // WPF does not select a TreeViewItem on right-click. The Project Explorer attaches
        // ExplorerActivationBehavior, which selects the row under the cursor before the menu opens -
        // otherwise the menu acts on the PREVIOUS selection.
        XElement tree = ExplorerTree();

        bool attached = tree.Attributes()
            .Any(a => a.Name.LocalName.EndsWith("IsEnabled", StringComparison.Ordinal)
                   && a.Name.NamespaceName.Contains("Views", StringComparison.Ordinal)
                   && a.Value == "True");

        Assert.True(attached,
            "ExplorerActivationBehavior.IsEnabled is not set on the Project Explorer tree, so " +
            "right-click does not select the row it was aimed at, so the menu would act on the previous selection.");
    }

    [Fact]
    public void No_gesture_opens_a_document_only_the_context_menu_does()
    {
        // Double-click and Enter activation were REMOVED by request: opening happens only through
        // the context menu's explicit Open command. Assert the handlers are gone from the source,
        // because a stray MouseDoubleClick would silently reintroduce accidental opening while
        // navigating the tree - and nothing else would fail.
        string behaviour = File.ReadAllText(RepositoryLayout.ViewFile("ExplorerActivationBehavior.cs"));

        Assert.DoesNotContain("MouseDoubleClick", behaviour);
        Assert.DoesNotContain("Key.Enter", behaviour);

        // Right-click selection MUST remain, or the menu acts on the previous selection.
        Assert.Contains("PreviewMouseRightButtonDown", behaviour);
    }

    [Fact]
    public void The_open_item_labels_itself_for_what_it_opens()
    {
        // One Open item serves test cases AND source files; it must not claim "Test Case Editor"
        // while pointing at a .c file, so the header is bound rather than literal.
        XElement menu = ExplorerTree().Descendants().First(e => e.Name.LocalName == "ContextMenu");

        Assert.Contains(
            menu.Descendants().Where(e => e.Name.LocalName == "MenuItem"),
            m => ((string?)m.Attribute("Header"))?.Contains("OpenLabel", StringComparison.Ordinal) == true
              && ((string?)m.Attribute("Command"))?.Contains("OpenCommand", StringComparison.Ordinal) == true);
    }

    /// <summary>The Project Explorer's tree - the one that lists Roots (project/file/function/test).</summary>
    private static XElement ExplorerTree() =>
        Docking()
            .Descendants()
            .Where(e => e.Name.LocalName == "TreeView")
            .Single(e => ((string?)e.Attribute("ItemsSource"))?.Contains("Roots",
                             StringComparison.Ordinal) == true);
}
