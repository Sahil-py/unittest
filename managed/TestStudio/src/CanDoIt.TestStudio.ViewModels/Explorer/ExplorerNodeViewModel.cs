using System.Collections.ObjectModel;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Selection;
using CommunityToolkit.Mvvm.ComponentModel;

namespace CanDoIt.TestStudio.ViewModels.Explorer;

/// <summary>
/// One node in the Project Explorer tree.
/// </summary>
/// <remarks>
/// <para>
/// MODEL DATA AND UI STATE ARE SEPARATE, by design (Stage 7 task). The node's IDENTITY - its
/// kind, title, icon and the snapshot record it represents - is immutable and set once from
/// the snapshot. Only <see cref="IsExpanded"/> and <see cref="IsSelected"/> are mutable, and
/// they are UI state that never flows back into the model. The snapshot cannot be edited
/// through a node.
/// </para>
/// <para>
/// CHILDREN ARE LAZY, which is what makes a 100k-function project openable. A node does not
/// build its children until it is first expanded; before that it holds a single placeholder
/// so the tree still draws an expander. Combined with TreeView UI virtualization, opening a
/// large project materialises only the handful of nodes actually on screen, and expanding a
/// node touches only that node's direct children - never the whole subtree, and never the
/// engine (the snapshot is already in memory).
/// </para>
/// </remarks>
public sealed partial class ExplorerNodeViewModel : ObservableObject
{
    /// <summary>Shown under an unexpanded expandable node so the expander renders.</summary>
    private static readonly ExplorerNodeViewModel Placeholder =
        new("…", SelectedKind.Project, "", null, null, null);

    private readonly Func<IReadOnlyList<ExplorerNodeViewModel>>? _childFactory;
    private readonly Action<Selection>? _onSelected;
    private readonly Action<DocumentKey>? _onActivated;
    private readonly DocumentKey? _documentKey;
    private readonly Selection? _selection;
    private bool _childrenLoaded;

    private ExplorerNodeViewModel(
        string title,
        SelectedKind kind,
        string iconKey,
        object? model,
        Func<IReadOnlyList<ExplorerNodeViewModel>>? childFactory,
        Action<Selection>? onSelected,
        DocumentKey? documentKey = null,
        Action<DocumentKey>? onActivated = null,
        TestMeter? meter = null,
        Core.Engine.TestVerdict? verdict = null)
    {
        Title = title;
        Kind = kind;
        IconKey = iconKey;
        Meter = meter;
        Verdict = verdict;
        _childFactory = childFactory;
        _onSelected = onSelected;
        _onActivated = onActivated;
        _documentKey = documentKey;
        _selection = model is null ? null : new Selection(kind, model);

        Children = [];
        if (_childFactory is not null)
        {
            // The placeholder makes the node show an expander without paying to build the
            // real children now. It is swapped out the first time the node expands.
            Children.Add(Placeholder);
        }
    }

    /// <summary>Creates a real node. Children, if any, are produced lazily by the factory.</summary>
    /// <param name="documentKey">
    /// The document this node opens on activation, or null if the node has no document (an
    /// Environment groups Units; it is not itself a work surface).
    /// </param>
    /// <param name="onActivated">Invoked with <paramref name="documentKey"/> when the node is activated.</param>
    public static ExplorerNodeViewModel Create(
        string title,
        SelectedKind kind,
        string iconKey,
        object model,
        Func<IReadOnlyList<ExplorerNodeViewModel>>? childFactory,
        Action<Selection> onSelected,
        DocumentKey? documentKey = null,
        Action<DocumentKey>? onActivated = null,
        TestMeter? meter = null,
        Core.Engine.TestVerdict? verdict = null) =>
        new(title, kind, iconKey, model, childFactory, onSelected, documentKey, onActivated, meter, verdict);

    /// <summary>Display text.</summary>
    public string Title { get; }

    /// <summary>
    /// The test-result meter (passed / failed / pending), for a function node that has tests, or
    /// null otherwise. The tree rebuilds when results change, so the meter is always current.
    /// </summary>
    public TestMeter? Meter { get; }

    /// <summary>Whether this node has a meter to render.</summary>
    public bool HasMeter => Meter is { HasTests: true };

    /// <summary>The last verdict, for a test-case node - drives its status glyph. Null for others.</summary>
    public Core.Engine.TestVerdict? Verdict { get; }

    /// <summary>
    /// The verdict as a plain string key for the status glyph's trigger: "Pass", "Fail" or "Pending".
    /// </summary>
    /// <remarks>
    /// A STRING on purpose. A WPF DataTrigger cannot reliably match a nullable enum
    /// (<see cref="TestVerdict"/>?) against a string Value, so triggering on <see cref="Verdict"/>
    /// directly left every glyph on its "pending" default even after a passing run. Folding the
    /// verdict to a non-null string here makes the trigger a plain string comparison, which always
    /// matches. Error folds to "Fail" - a test that could not execute is not a pass.
    /// </remarks>
    public string VerdictKey => Verdict switch
    {
        Core.Engine.TestVerdict.Pass => "Pass",
        Core.Engine.TestVerdict.Fail or Core.Engine.TestVerdict.Error => "Fail",
        _ => "Pending",
    };

    /// <summary>Whether this node is a test case (and so shows a pass/fail status glyph).</summary>
    public bool IsTestCase => Kind == SelectedKind.Test;

    /// <summary>What kind of entity this node is, for icon and selection.</summary>
    public SelectedKind Kind { get; }

    /// <summary>Icon resource key, resolved by the view.</summary>
    public string IconKey { get; }

    /// <summary>Materialised children. Lazy: empty (bar a placeholder) until first expanded.</summary>
    public ObservableCollection<ExplorerNodeViewModel> Children { get; }

    /// <summary>Whether this node can expand.</summary>
    public bool HasChildren => _childFactory is not null;

    /// <summary>Whether the node is expanded. Loading its children is a side effect of the first expand.</summary>
    [ObservableProperty]
    private bool _isExpanded;

    /// <summary>Whether the node is selected. Setting it true publishes the selection.</summary>
    [ObservableProperty]
    private bool _isSelected;

    partial void OnIsExpandedChanged(bool value)
    {
        if (value)
        {
            EnsureChildrenLoaded();
        }
    }

    partial void OnIsSelectedChanged(bool value)
    {
        // Only a becoming-selected node publishes; deselection is implied by the next
        // selection. The context itself de-dupes and guards re-entrancy.
        if (value && _selection is not null)
        {
            _onSelected?.Invoke(_selection);
        }
    }

    /// <summary>Whether activating this node opens a document.</summary>
    public bool IsOpenable => _documentKey is not null;

    /// <summary>
    /// Opens this node's document, if it has one, by REQUESTING navigation.
    /// </summary>
    /// <remarks>
    /// The node knows nothing of the document manager (Commandment 3): it hands its
    /// <see cref="DocumentKey"/> to the navigation callback and lets the service decide. A node
    /// without a document (an Environment) does nothing, so double-clicking a grouping node is
    /// harmlessly inert.
    /// </remarks>
    public void Activate()
    {
        if (_documentKey is { } key)
        {
            _onActivated?.Invoke(key);
        }
    }

    /// <summary>
    /// Builds the real children on first expand, replacing the placeholder.
    /// </summary>
    /// <remarks>
    /// Idempotent: guarded by <see cref="_childrenLoaded"/> so re-expanding never rebuilds.
    /// The factory reads already-in-memory snapshot data, so this is a pure allocation with
    /// no engine call and no I/O - the cost is one level of nodes, not the subtree.
    /// </remarks>
    private void EnsureChildrenLoaded()
    {
        if (_childrenLoaded || _childFactory is null)
        {
            return;
        }

        _childrenLoaded = true;
        Children.Clear();
        foreach (ExplorerNodeViewModel child in _childFactory())
        {
            Children.Add(child);
        }
    }
}
