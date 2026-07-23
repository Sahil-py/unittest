namespace CanDoIt.TestStudio.ViewModels.Panes;

/*
  The still-placeholder tool panes.

  Explorer and Properties graduated to their own files once they gained real behaviour in
  Phase 2; Results and Source remain simple until their phase arrives. They stay grouped
  because each is still just a title, a stable ContentId and an empty-state sentence.

  ContentId values are PERSISTED DATA (see ToolPaneViewModel). Do not rename them.
*/

/// <summary>Results: outcomes of the current run.</summary>
public sealed class ResultsPaneViewModel() : ToolPaneViewModel("pane.results", "Results")
{
    /// <summary>
    /// States WHY rather than merely that there is nothing here.
    /// </summary>
    /// <remarks>
    /// Stage 5.1 §12's "unsupported feature" state, and the honest reading of the Stage 7
    /// audit: running tests needs BuildApi, which the ABI does not export yet (Stage 7.1
    /// Phase 0b). Showing an empty grid would imply the feature works and found nothing.
    /// </remarks>
    public override string EmptyStateMessage =>
        "Running tests is unavailable: the engine does not expose execution in this build.";
}

/// <summary>Source Viewer: the function under test. Read-only, always (Stage 5.3 §11).</summary>
public sealed class SourceViewerPaneViewModel() : ToolPaneViewModel("pane.source", "Source Viewer")
{
    /// <inheritdoc />
    public override string EmptyStateMessage => "Select a function to preview its source.";
}
