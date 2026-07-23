using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Core.Workspace;

namespace CanDoIt.TestStudio.ViewModels.Explorer;

/// <summary>
/// Turns an open <see cref="Workspace"/>'s filesystem tree into Explorer node ViewModels.
/// </summary>
/// <remarks>
/// The same lazy, selection-publishing node type the domain tree uses (Stage 7). A FILE node
/// carries the <see cref="DocumentKey"/> that opens it, so activation flows through navigation
/// exactly like every other document; a FOLDER node groups and has no document. Children are
/// wired as lazy factories, so a large repository realises node ViewModels only where expanded.
/// </remarks>
public sealed class WorkspaceTreeBuilder
{
    private readonly Action<Selection> _onSelected;
    private readonly Action<DocumentKey> _onActivated;
    private readonly IAbiProvider _abi;
    private readonly GeneratedTestStore _tests;

    /// <summary>Creates a builder whose nodes publish selection and request navigation.</summary>
    /// <param name="abi">
    /// The analysed model the FUNCTION nodes come from. The tree is a view of the engine's
    /// semantic result, never a second parse of the source.
    /// </param>
    public WorkspaceTreeBuilder(Action<Selection> onSelected, Action<DocumentKey> onActivated,
                                IAbiProvider abi, GeneratedTestStore tests)
    {
        _onSelected = onSelected ?? throw new ArgumentNullException(nameof(onSelected));
        _onActivated = onActivated ?? throw new ArgumentNullException(nameof(onActivated));
        _abi = abi ?? throw new ArgumentNullException(nameof(abi));
        _tests = tests ?? throw new ArgumentNullException(nameof(tests));
    }

    /// <summary>Builds the root folder node for <paramref name="workspace"/>.</summary>
    public ExplorerNodeViewModel BuildRoot(Workspace workspace)
    {
        ArgumentNullException.ThrowIfNull(workspace);
        return BuildFolder(workspace.Root);
    }

    private ExplorerNodeViewModel BuildFolder(WorkspaceItem folder) =>
        ExplorerNodeViewModel.Create(
            title: folder.Name,
            kind: SelectedKind.Folder,
            iconKey: "icon.explorer",
            model: folder,
            childFactory: folder.Children.Count == 0
                ? null
                : () => folder.Children.Select(BuildChild).ToList(),
            onSelected: _onSelected);

    private ExplorerNodeViewModel BuildChild(WorkspaceItem item) =>
        item.Kind == WorkspaceItemKind.Folder ? BuildFolder(item) : BuildFile(item);

    private ExplorerNodeViewModel BuildFile(WorkspaceItem file) =>
        ExplorerNodeViewModel.Create(
            title: file.Name,
            kind: SelectedKind.File,
            iconKey: "icon.file",
            model: file,
            // Functions hang under the file that defines them, which is where an engineer looks
            // for them. The factory is supplied only when the analysis actually found functions,
            // so a header or an unanalysed file shows no expander rather than an empty one. The
            // tree rebuilds on IAbiProvider.Changed, so a file gains its expander when analysis
            // completes.
            childFactory: HasFunctions(file.FullPath) ? () => BuildFunctions(file.FullPath) : null,
            onSelected: _onSelected,
            documentKey: DocumentKey.FunctionSource(file.FullPath),
            onActivated: _onActivated);

    /// <summary>
    /// Function nodes for one file, taken from the EXISTING semantic snapshot.
    /// </summary>
    /// <remarks>
    /// No parsing happens here. The engine already analysed the workspace and
    /// <see cref="IAbiProvider"/> holds the result; the tree is a view of that model. Re-deriving
    /// functions in the UI would give two answers to one question and they would drift.
    ///
    /// A file the analysis has not covered - a header, or anything analysed unsuccessfully -
    /// simply has no children.
    /// </remarks>
    /// <summary>Whether the analysis found any function in this file, for the expander.</summary>
    private bool HasFunctions(string filePath) =>
        _abi.Current.FindTranslationUnit(filePath) is { Functions.Count: > 0 };

    private List<ExplorerNodeViewModel> BuildFunctions(string filePath)
    {
        ITranslationUnit? unit = _abi.Current.FindTranslationUnit(filePath);
        if (unit is null)
        {
            return [];
        }

        return unit.Functions.Select(fn => ExplorerNodeViewModel.Create(
            title: fn.Name,
            kind: SelectedKind.Function,
            iconKey: "icon.function",
            model: fn,
            // Generated tests hang under the function that owns them, so the tree shows the whole
            // picture - unit, function, and what has been generated for it - without changing pane.
            //
            // NULL until tests exist, so a function with none shows no expander. HasChildren is
            // "has a factory", so supplying one unconditionally put a + on every function and
            // promised something to expand that was not there. The node gains its expander when
            // the tree rebuilds on GeneratedTestStore.Changed, which is why the factory does not
            // need to exist ahead of the data.
            childFactory: _tests.Has(fn.Name) ? () => BuildTests(filePath, fn.Name) : null,
            onSelected: _onSelected,
            documentKey: DocumentKey.FunctionSource(filePath),
            onActivated: _onActivated,
            // A VectorCAST-style pass/fail/pending meter, for a function that has generated tests.
            // The tree rebuilds on GeneratedTestStore.Changed (which a run raises), so the meter
            // reflects the latest verdicts without any observation of its own.
            meter: _tests.Has(fn.Name) ? TestMeter.From(_tests.For(fn.Name)) : null)).ToList();
    }

    /// <summary>Test-case nodes for one function, from the shared store.</summary>
    /// <remarks>
    /// Empty until something has been generated - which is why the factory is always supplied
    /// rather than being null for functions with no tests yet: the node must be able to gain
    /// children after a later generation without the tree being rebuilt from scratch.
    ///
    /// Each test node carries the Test Case Editor's <see cref="DocumentKey"/>, built HERE where the
    /// defining file is in scope. Activating a test - double-click, Enter, or the context menu -
    /// opens the editor for its function, so the Project Explorer is the one place tests are opened
    /// from. There is no separate Test Explorer to keep in step. The editor is scoped to the
    /// function (never one tab per case), matching how VectorCAST scopes cases under a subprogram,
    /// so every case under a function resolves to the same document.
    /// </remarks>
    private List<ExplorerNodeViewModel> BuildTests(string filePath, string cutName) =>
        _tests.For(cutName).Select(t => ExplorerNodeViewModel.Create(
            title: t.Name,
            kind: SelectedKind.Test,
            iconKey: "icon.test",
            model: t,
            childFactory: null,
            onSelected: _onSelected,
            documentKey: DocumentKey.TestEditor(filePath, cutName),
            onActivated: _onActivated,
            // The test's last verdict drives its pass/fail status glyph. Rebuilt on a run, so current.
            verdict: t.LastResult)).ToList();
}
