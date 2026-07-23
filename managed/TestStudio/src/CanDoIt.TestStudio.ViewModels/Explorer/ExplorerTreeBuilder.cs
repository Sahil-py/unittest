using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Core.Snapshot;

namespace CanDoIt.TestStudio.ViewModels.Explorer;

/// <summary>
/// Turns an immutable <see cref="ProjectSnapshot"/> into Explorer node ViewModels.
/// </summary>
/// <remarks>
/// <para>
/// The mapping mirrors the frozen domain hierarchy exactly - Project, Environment, Unit,
/// Function, Test (Stage 5 §1) - and nothing else. Each level's children are wired as a LAZY
/// factory, so building the root for a 100k-function project allocates one project node and
/// a closure per environment, not the whole tree. The subtree is realised only where the user
/// actually expands.
/// </para>
/// <para>
/// The builder captures snapshot slices in the child factories rather than flattening or
/// copying them, so the snapshot is traversed once and never duplicated (Stage 7 task:
/// "traverse snapshot data once", "avoid unnecessary allocations").
/// </para>
/// </remarks>
public sealed class ExplorerTreeBuilder
{
    private readonly Action<Selection> _onSelected;
    private readonly Action<DocumentKey> _onActivated;

    /// <summary>
    /// Creates a builder whose nodes publish selection through <paramref name="onSelected"/> and
    /// request document navigation through <paramref name="onActivated"/>.
    /// </summary>
    public ExplorerTreeBuilder(Action<Selection> onSelected, Action<DocumentKey> onActivated)
    {
        _onSelected = onSelected ?? throw new ArgumentNullException(nameof(onSelected));
        _onActivated = onActivated ?? throw new ArgumentNullException(nameof(onActivated));
    }

    /// <summary>Builds the single root project node for <paramref name="snapshot"/>.</summary>
    public ExplorerNodeViewModel BuildRoot(ProjectSnapshot snapshot)
    {
        ArgumentNullException.ThrowIfNull(snapshot);

        return ExplorerNodeViewModel.Create(
            title: snapshot.Name,
            kind: SelectedKind.Project,
            iconKey: "icon.project",
            model: snapshot,
            childFactory: snapshot.Environments.Count == 0
                ? null
                : () => snapshot.Environments.Select(BuildEnvironment).ToList(),
            onSelected: _onSelected,
            documentKey: DocumentKey.ProjectOverview(snapshot.Path),
            onActivated: _onActivated);
    }

    private ExplorerNodeViewModel BuildEnvironment(EnvironmentSnapshot environment) =>
        // An Environment groups Units; it is not itself a work surface, so it has no document.
        ExplorerNodeViewModel.Create(
            title: environment.Name,
            kind: SelectedKind.Environment,
            iconKey: "icon.explorer",
            model: environment,
            childFactory: environment.Units.Count == 0
                ? null
                : () => environment.Units.Select(BuildUnit).ToList(),
            onSelected: _onSelected);

    private ExplorerNodeViewModel BuildUnit(UnitSnapshot unit) =>
        ExplorerNodeViewModel.Create(
            title: unit.Name,
            kind: SelectedKind.Unit,
            iconKey: "icon.source",
            model: unit,
            childFactory: unit.Functions.Count == 0
                ? null
                : () => unit.Functions.Select(f => BuildFunction(unit, f)).ToList(),
            onSelected: _onSelected,
            documentKey: DocumentKey.FunctionSource(unit.Path),
            onActivated: _onActivated);

    private ExplorerNodeViewModel BuildFunction(UnitSnapshot unit, FunctionSnapshot function) =>
        // A function opens the source of the unit that defines it; the unit owns the file path.
        ExplorerNodeViewModel.Create(
            title: function.Name,
            kind: SelectedKind.Function,
            iconKey: "icon.results",
            model: function,
            childFactory: function.Tests.Count == 0
                ? null
                : () => function.Tests.Select(BuildTest).ToList(),
            onSelected: _onSelected,
            documentKey: DocumentKey.FunctionSource(unit.Path),
            onActivated: _onActivated);

    private ExplorerNodeViewModel BuildTest(TestSnapshot test) =>
        ExplorerNodeViewModel.Create(
            title: test.Name,
            kind: SelectedKind.Test,
            iconKey: "icon.results",
            model: test,
            childFactory: null,       // tests are leaves
            onSelected: _onSelected);
}
