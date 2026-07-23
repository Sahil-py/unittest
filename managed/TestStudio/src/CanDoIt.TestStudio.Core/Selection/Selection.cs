namespace CanDoIt.TestStudio.Core.Selection;

/// <summary>Which kind of entity is selected in the Explorer.</summary>
public enum SelectedKind
{
    Project,
    Environment,
    Unit,
    Function,
    Test,

    // Filesystem workspace (M3): the Explorer browses folders and files on disk. These are a
    // different axis from the domain hierarchy above and never mix in one selection.
    Folder,
    File
}

/// <summary>
/// What is currently selected: its kind and the snapshot record behind it.
/// </summary>
/// <remarks>
/// The payload is the immutable snapshot record (a <c>ProjectSnapshot</c>, <c>UnitSnapshot</c>,
/// and so on), NOT the node ViewModel. Carrying the model rather than the VM is what lets the
/// Properties pane read a selection without referencing the Explorer's ViewModels - the two
/// panes share only this Core type. It also keeps UI selection state (which node is
/// highlighted) cleanly separate from model data (Stage 7 task requirement).
/// </remarks>
public sealed record Selection(SelectedKind Kind, object Model);

/// <summary>
/// The single source of truth for what is selected across the workspace.
/// </summary>
/// <remarks>
/// <para>
/// Stage 6 §8: exactly one owner of selection, observed by everyone who cares (Explorer,
/// Properties, later the breadcrumb and run target). Two panes cannot disagree about the
/// selection because neither owns it - they both go through this.
/// </para>
/// <para>
/// Implementations MUST guard re-entrancy (Stage 7 A1): a handler of <see cref="Changed"/>
/// that sets the selection again must not recurse.
/// </para>
/// </remarks>
public interface ISelectionContext
{
    /// <summary>The current selection, or null when nothing is selected.</summary>
    Selection? Current { get; }

    /// <summary>Sets the selection and notifies observers. A no-op if unchanged.</summary>
    void Set(Selection? selection);

    /// <summary>Raised after the selection changes.</summary>
    event EventHandler<Selection?>? Changed;
}
