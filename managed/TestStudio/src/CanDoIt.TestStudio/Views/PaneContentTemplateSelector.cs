using System.Windows;
using System.Windows.Controls;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.ViewModels.Panes;

namespace CanDoIt.TestStudio.Views;

/// <summary>
/// Chooses the content template for a docked pane by its identity.
/// </summary>
/// <remarks>
/// <para>
/// A view-layer object, not architecture: it maps a pane to the visual that renders it. It
/// exists so each pane can present a tailored empty state - a domain-hierarchy hint for the
/// Explorer, a welcome screen for the centre, a live log for Output - rather than the single
/// centred sentence Task 2 shipped, which read as unfinished (Stage 5.1 §12 wants a
/// meaningful empty state, never a blank void).
/// </para>
/// <para>
/// Templates are supplied from XAML so the visuals live in the resource dictionary where
/// every other style lives; this class only decides WHICH one applies. Selection is by the
/// pane's stable <c>ContentId</c>, so it survives pane reordering and does not depend on VM
/// runtime type identity.
/// </para>
/// </remarks>
public sealed class PaneContentTemplateSelector : DataTemplateSelector
{
    /// <summary>Welcome / "no project" screen for the central Source Viewer pane.</summary>
    public DataTemplate? WelcomeTemplate { get; set; }

    /// <summary>Domain-hierarchy hint for the Project Explorer.</summary>
    public DataTemplate? ExplorerTemplate { get; set; }

    /// <summary>Sample property grid for the Properties pane.</summary>
    public DataTemplate? PropertiesTemplate { get; set; }

    /// <summary>Live log list for the Output pane.</summary>
    public DataTemplate? OutputTemplate { get; set; }

    /// <summary>Informative placeholder for the Results pane.</summary>
    public DataTemplate? ResultsTemplate { get; set; }

    /// <summary>Function Browser: functions in the file being viewed (M4.1).</summary>
    public DataTemplate? FunctionsTemplate { get; set; }

    /// <summary>Read-only source-file text (M3).</summary>
    public DataTemplate? SourceTemplate { get; set; }

    /// <summary>Stand-in for a document kind whose feature is not built yet.</summary>
    public DataTemplate? PlaceholderTemplate { get; set; }

    /// <summary>The Test Case Editor (WI-07), scoped to one function.</summary>
    public DataTemplate? TestEditorTemplate { get; set; }

    /// <summary>Fallback: the pane's own empty-state sentence, centred.</summary>
    public DataTemplate? FallbackTemplate { get; set; }

    /// <inheritdoc />
    public override DataTemplate? SelectTemplate(object item, DependencyObject container)
    {
        // Matching on ContentId rather than on type keeps this in step with the layout
        // serializer, which also identifies panes by ContentId, and means a renamed VM class
        // does not silently fall through to the generic template.
        return item switch
        {
            // Documents identify themselves by DocumentKind; panes by ContentId. Two different
            // identity systems because they are two different concepts (UX Contract P4).
            IDocument { Key.Kind: DocumentKind.Welcome } => WelcomeTemplate ?? FallbackTemplate,

            // Source files (M3) render as read-only text.
            IDocument { Key.Kind: DocumentKind.FunctionSource } => SourceTemplate ?? FallbackTemplate,

            // The Test Case Editor (WI-07). Ahead of the placeholder branch, which owned this
            // kind until now and rendered a "coming soon" page over real generated tests.
            IDocument { Key.Kind: DocumentKind.TestEditor } =>
                TestEditorTemplate ?? PlaceholderTemplate ?? FallbackTemplate,

            // Document kinds whose real feature has not shipped yet render the placeholder. When
            // the owning feature registers its own template this stays as the safety net.
            IDocument { Key.Kind: DocumentKind.ProjectOverview } => PlaceholderTemplate ?? FallbackTemplate,
            // The WELCOME DOCUMENT owns the welcome screen. This previously pointed at
            // "pane.source" - a leftover from when Source Viewer was the centre pane - which
            // rendered the welcome inside Source Viewer and left the real Welcome document
            // showing only a bare fallback.
            ToolPaneViewModel { ContentId: "doc.welcome" } => WelcomeTemplate ?? FallbackTemplate,
            ToolPaneViewModel { ContentId: "pane.source" } => FallbackTemplate,
            ToolPaneViewModel { ContentId: "pane.explorer" } => ExplorerTemplate ?? FallbackTemplate,
            ToolPaneViewModel { ContentId: "pane.functions" } => FunctionsTemplate ?? FallbackTemplate,
            ToolPaneViewModel { ContentId: "pane.properties" } => PropertiesTemplate ?? FallbackTemplate,
            ToolPaneViewModel { ContentId: "pane.output" } => OutputTemplate ?? FallbackTemplate,
            ToolPaneViewModel { ContentId: "pane.results" } => ResultsTemplate ?? FallbackTemplate,

            // A pane we own but have no bespoke template for still gets the fallback, which
            // renders its empty-state sentence.
            ToolPaneViewModel => FallbackTemplate,

            // ANYTHING ELSE IS NOT OURS. Returning the fallback here was wrong: its bindings
            // (EmptyStateMessage) cannot resolve against foreign content, producing
            // "BindingExpression path error: 'EmptyStateMessage' property not found on
            // 'ContentPresenter'". Null means "no template", so WPF renders it normally.
            _ => null,
        };
    }
}
