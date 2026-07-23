using CanDoIt.TestStudio.Core.Documents;

namespace CanDoIt.TestStudio.Core.Navigation;

/// <summary>The workspace surfaces the shell can navigate to.</summary>
/// <remarks>
/// Names come from the approved surface inventory (Stage 5 §2). Commandment 16: backend
/// and product terminology is the only terminology - there is no "Module" or "Asset" here.
/// </remarks>
public enum WorkspaceSurface
{
    Explorer,
    TestEditor,
    SourceViewer,
    Results,
    Settings
}

/// <summary>
/// The single entry point for moving the user's attention to a workspace surface.
/// </summary>
/// <remarks>
/// <para>
/// Stage 5 §6 requires that Explorer, breadcrumb, Quick Open and the Command Palette all
/// resolve to ONE operation, so that no two navigation paths can disagree about what is
/// selected. That is why this interface exists before there is anything to navigate: every
/// future surface is written against it from the start, rather than being retrofitted once
/// three independent paths already exist.
/// </para>
/// <para>
/// Stage 7 (A1) warned that navigation and selection can form a cycle - Explorer sets
/// selection, selection notifies Explorer, which sets selection again. Implementations must
/// therefore be re-entrancy guarded, and views must REQUEST navigation rather than writing
/// selection state directly.
/// </para>
/// </remarks>
public interface INavigationService
{
    /// <summary>Brings <paramref name="surface"/> to the user's attention.</summary>
    /// <returns>False when the surface is not yet available in this build.</returns>
    bool NavigateTo(WorkspaceSurface surface);

    /// <summary>Raised after a successful navigation.</summary>
    event EventHandler<WorkspaceSurface>? Navigated;

    // ----- document navigation (Commandment 3: the ONLY path that opens a document) -----

    /// <summary>
    /// Opens <paramref name="key"/> - or activates it if already open - and records the move so
    /// the user can navigate back to where they were.
    /// </summary>
    /// <remarks>
    /// This is the single funnel every gesture resolves to (Explorer double-click, breadcrumb,
    /// Quick Open, a failure jump). Views REQUEST navigation; they never call the document
    /// manager themselves - that is what keeps four navigation paths from disagreeing.
    /// </remarks>
    void OpenDocument(DocumentKey key, OpenMode mode);

    /// <summary>The document the user is currently on, or null before the first navigation.</summary>
    DocumentKey? Location { get; }

    /// <summary>Whether there is a prior location to return to.</summary>
    bool CanGoBack { get; }

    /// <summary>Whether a back move can be undone by going forward.</summary>
    bool CanGoForward { get; }

    /// <summary>Returns to the previous location, if any.</summary>
    void GoBack();

    /// <summary>Re-applies a location undone by <see cref="GoBack"/>, if any.</summary>
    void GoForward();

    /// <summary>Raised after <see cref="Location"/> changes, by open, back or forward.</summary>
    event EventHandler<DocumentKey>? LocationChanged;
}
