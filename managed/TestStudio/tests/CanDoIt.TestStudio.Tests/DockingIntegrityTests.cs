using System.Xml.Linq;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Guards the docking regression found in Task 1A.
/// </summary>
/// <remarks>
/// <para>
/// THE BUG THIS PREVENTS. AvalonDock's <c>LayoutAnchorablePaneControl</c> has NO type-keyed
/// theme style. It is styled solely through the <c>AnchorablePaneControlStyle</c> resource,
/// which supplies SEVEN setters including the pane's ControlTemplate - and that template is
/// what hosts the draggable tab strip. Assigning a replacement style that is not
/// <c>BasedOn</c> the default silently deletes the template, which kills drag-docking,
/// floating, auto-hide AND content rendering in one move. The same is true of
/// <c>DocumentPaneControlStyle</c>.
/// </para>
/// <para>
/// WHY A SOURCE-LEVEL TEST. Drag-and-drop cannot be exercised without real UI automation,
/// which Stage 7 §7 deliberately keeps out of this suite. What CAN be checked cheaply is the
/// precondition that caused the breakage: the shell must not hand AvalonDock a pane-control
/// style lacking both a Template and a BasedOn. That is the actual defect, and this catches
/// it at build time rather than by manual drag testing.
/// </para>
/// </remarks>
public sealed class DockingIntegrityTests
{
    private static readonly XNamespace Xaml = "http://schemas.microsoft.com/winfx/2006/xaml";

    private static XDocument Shell() =>
        XDocument.Load(Path.Combine(
            RepositoryLayout.AppProjectDirectory.FullName, "Views", "ShellWindow.xaml"));

    private static XDocument Docking() =>
        XDocument.Load(RepositoryLayout.ThemeFile("Docking.xaml"));

    /// <summary>
    /// The DockingManager must not override the pane-control styles, unless the replacement
    /// style is BasedOn AvalonDock's default (which this project does not do).
    /// </summary>
    [Theory]
    [InlineData("AnchorablePaneControlStyle")]
    [InlineData("DocumentPaneControlStyle")]
    public void DockingManager_does_not_replace_pane_control_styles(string attribute)
    {
        XElement manager = Shell()
            .Descendants()
            .Single(e => e.Name.LocalName == "DockingManager");

        Assert.True(
            manager.Attribute(attribute) is null,
            $"ShellWindow sets {attribute}. AvalonDock supplies that pane's ControlTemplate " +
            "through this resource and has no type-keyed fallback, so replacing it without " +
            "BasedOn deletes the draggable tab strip and breaks docking. Theme the pane via " +
            "its content template instead.");
    }

    /// <summary>No lingering bare style targeting the anchorable pane control.</summary>
    [Fact]
    public void No_bare_style_targets_the_anchorable_pane_control()
    {
        XElement[] offenders = Docking()
            .Descendants()
            .Where(e => e.Name.LocalName == "Style")
            .Where(e => e.Attribute("TargetType")?.Value.Contains(
                            "LayoutAnchorablePaneControl", StringComparison.Ordinal) == true)
            .Where(e => e.Attribute("BasedOn") is null)
            .ToArray();

        Assert.True(
            offenders.Length == 0,
            "A Style targets LayoutAnchorablePaneControl without BasedOn. That deletes the " +
            "pane ControlTemplate and breaks drag-docking - the Task 1A regression.");
    }

    /// <summary>
    /// Panes must keep the capabilities a normal AvalonDock application has.
    /// </summary>
    /// <remarks>
    /// Explicitly setting these to False on every anchorable would remove close/hide
    /// affordances the approved design shows. Docking itself is governed by CanMove/CanFloat
    /// (left at their defaults), but this keeps the panes behaving like a standard app.
    /// </remarks>
    [Fact]
    public void Anchorables_do_not_disable_standard_capabilities()
    {
        XElement[] restricted = Shell()
            .Descendants()
            .Where(e => e.Name.LocalName == "LayoutAnchorable")
            .Where(e => e.Attribute("CanMove")?.Value == "False"
                     || e.Attribute("CanFloat")?.Value == "False"
                     || e.Attribute("CanAutoHide")?.Value == "False")
            .ToArray();

        Assert.True(
            restricted.Length == 0,
            "An anchorable disables CanMove/CanFloat/CanAutoHide, which would prevent the " +
            "docking interactions the shell requires.");
    }

    /// <summary>Every declared anchorable carries a ContentId, which is how content is bound.</summary>
    /// <remarks>
    /// Content and titles are attached by walking the layout and matching ContentId, and the
    /// layout serializer reconnects restored panes the same way. An anchorable without one
    /// would silently render as its own type name.
    /// </remarks>
    [Fact]
    public void Every_anchorable_declares_a_content_id()
    {
        XElement[] anchorables = Shell()
            .Descendants()
            .Where(e => e.Name.LocalName == "LayoutAnchorable")
            .ToArray();

        Assert.NotEmpty(anchorables);
        Assert.All(anchorables, a =>
            Assert.False(string.IsNullOrWhiteSpace(a.Attribute("ContentId")?.Value)));
    }
}
