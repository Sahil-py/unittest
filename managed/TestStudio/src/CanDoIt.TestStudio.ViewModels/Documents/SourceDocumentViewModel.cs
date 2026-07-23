using System.Collections.ObjectModel;
using System.IO;
using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Core.Threading;
using CommunityToolkit.Mvvm.ComponentModel;

namespace CanDoIt.TestStudio.ViewModels.Documents;

/// <summary>
/// A read-only view of a source file, with a per-line coverage overlay once tests have run.
/// </summary>
/// <remarks>
/// <para>
/// The text is loaded once and split into <see cref="SourceLine"/>s so each line can carry a
/// coverage state. Identity is the <see cref="DocumentKey"/>; the real (original-case) path is
/// resolved from the workspace by the factory and passed in.
/// </para>
/// <para>
/// COVERAGE is layered on reactively. When a function in this file is generated for and run, the
/// store changes; the view re-reads coverage for every function in this file that has tests, folds
/// their maps onto the lines, and colours them. Before any run the lines are unpainted - "not
/// measured", which is a different thing from "0%". The coverage dependencies are optional so a
/// bare text view (and tests) can construct without them.
/// </para>
/// </remarks>
public sealed partial class SourceDocumentViewModel : ObservableObject, IDocument
{
    private const long MaxBytes = 8 * 1024 * 1024;

    private readonly string? _path;
    private readonly IEngineGateway? _gateway;
    private readonly GeneratedTestStore? _store;
    private readonly IAbiProvider? _abi;
    private readonly IUiDispatcher? _dispatcher;
    private readonly ISelectionContext? _selection;

    /// <summary>Creates the document. The coverage dependencies are optional (text-only without them).</summary>
    public SourceDocumentViewModel(
        DocumentKey key, string? fullPath,
        IEngineGateway? gateway = null, GeneratedTestStore? store = null,
        IAbiProvider? abi = null, IUiDispatcher? dispatcher = null,
        ISelectionContext? selection = null)
    {
        Key = key;
        _path = fullPath;
        _gateway = gateway;
        _store = store;
        _abi = abi;
        _dispatcher = dispatcher;
        _selection = selection;

        Title = fullPath is not null ? Path.GetFileName(fullPath) : DisplayNameFrom(key);
        Text = Load(fullPath);
        SplitIntoLines();

        // Coverage appears when a run finishes; the store is the signal. First refresh runs now in
        // case tests already ran before this document opened.
        if (_store is not null)
        {
            _store.Changed += OnStoreChanged;
            _ = RefreshCoverageAsync();
        }

        // The overlay follows the Project Explorer selection: pick a test case and the source shows
        // THAT test's execution path; pick its function and it shows the aggregate. This is the
        // primary way to choose a scope - the dropdown mirrors it for anyone who prefers it.
        if (_selection is not null)
        {
            _selection.Changed += OnSelectionChanged;
            SyncScopeToSelection(_selection.Current);
        }
    }

    /// <inheritdoc />
    public DocumentKey Key { get; }

    /// <inheritdoc />
    public string Title { get; }

    /// <summary>The file's contents, read-only. Also carries a friendly message on failure.</summary>
    public string Text { get; }

    /// <summary>The file as numbered lines, each with an optional coverage state.</summary>
    public ObservableCollection<SourceLine> Lines { get; } = [];

    /// <summary>True once any line has a measured coverage state - drives the overlay legend.</summary>
    [ObservableProperty]
    private bool _hasCoverage;

    /// <summary>
    /// The coverage scopes the overlay can show: "All tests" (the aggregate) and one per generated
    /// test. Selecting a test shows only the lines THAT test executed - its execution path.
    /// </summary>
    public ObservableCollection<CoverageScope> CoverageScopes { get; } = [];

    /// <summary>Whether there is more than the aggregate to choose from - drives the selector's visibility.</summary>
    public bool HasCoverageScopes => CoverageScopes.Count > 1;

    /// <summary>The chosen scope. Changing it recolours the overlay for that scope.</summary>
    [ObservableProperty]
    private CoverageScope? _selectedScope;

    // Set while the scope list is being rebuilt inside a refresh, so re-selecting the surviving
    // scope does not launch a second, recursive refresh.
    private bool _suppressScopeRefresh;

    partial void OnSelectedScopeChanged(CoverageScope? value)
    {
        if (!_suppressScopeRefresh)
        {
            _ = RefreshCoverageAsync();
        }
    }

    /// <inheritdoc />
    public bool CanSave => false;

    /// <inheritdoc />
    public bool IsDirty => false;

    /// <inheritdoc />
    public void Dispose()
    {
        if (_store is not null)
        {
            _store.Changed -= OnStoreChanged;
        }

        if (_selection is not null)
        {
            _selection.Changed -= OnSelectionChanged;
        }
    }

    private void OnStoreChanged(object? sender, EventArgs e) => _ = RefreshCoverageAsync();

    private void OnSelectionChanged(object? sender, Selection? e) => SyncScopeToSelection(e);

    /// <summary>
    /// Drives the coverage scope from the shared selection: a test case in this file selects that
    /// test's scope; its function selects the aggregate. Selections elsewhere leave the scope alone,
    /// so switching files or panes does not wipe what the user was looking at.
    /// </summary>
    private void SyncScopeToSelection(Selection? selection)
    {
        if (_store is null || _abi is null || _path is null)
        {
            return;
        }

        switch (selection)
        {
            case { Kind: SelectedKind.Test, Model: TestCaseRef test } when DefinedInThisFile(test.Cut):
                IReadOnlyList<TestCaseRef> tests = _store.For(test.Cut);
                int index = IndexOf(tests, test);
                if (index >= 0)
                {
                    CoverageScope? scope = CoverageScopes.FirstOrDefault(
                        s => s.TestIndex == index &&
                             string.Equals(s.CutName, test.Cut, StringComparison.Ordinal));
                    if (scope is not null)
                    {
                        SelectedScope = scope;   // change raises the refresh
                    }
                }
                break;

            case { Kind: SelectedKind.Function, Model: IFunctionSymbol fn }
                when string.Equals(fn.Location.File, _path, StringComparison.OrdinalIgnoreCase):
                SelectedScope = CoverageScope.Aggregate;
                break;
        }
    }

    private bool DefinedInThisFile(string cutName)
    {
        ITranslationUnit? unit = _abi!.Current.FindTranslationUnit(_path!);
        return unit is not null &&
               unit.Functions.Any(f => string.Equals(f.Name, cutName, StringComparison.Ordinal));
    }

    // The test's ordinal in the store list - the SAME index RebuildScopes assigns to its scope,
    // matched by identity (Id + Name) rather than reference so it survives a rebuilt snapshot.
    private static int IndexOf(IReadOnlyList<TestCaseRef> tests, TestCaseRef target)
    {
        for (int i = 0; i < tests.Count; i++)
        {
            if (tests[i].Id == target.Id && string.Equals(tests[i].Name, target.Name, StringComparison.Ordinal))
            {
                return i;
            }
        }

        return -1;
    }

    private void SplitIntoLines()
    {
        Lines.Clear();
        // Normalise CRLF/CR to LF so line numbers match the engine's (which counts source lines).
        string[] raw = Text.Replace("\r\n", "\n").Replace('\r', '\n').Split('\n');
        for (int i = 0; i < raw.Length; i++)
        {
            Lines.Add(new SourceLine(i + 1, raw[i]));
        }
    }

    /// <summary>
    /// Rebuilds the scope list and folds coverage for the selected scope onto the source lines.
    /// </summary>
    /// <remarks>
    /// The aggregate scope unions every function's coverage (functions in one file do not share
    /// lines); a per-test scope shows only that one test's execution path. Runs on a background
    /// continuation and posts the result to the UI thread, because the collections are bound.
    /// </remarks>
    private async Task RefreshCoverageAsync()
    {
        if (_gateway is null || _store is null || _abi is null || _dispatcher is null || _path is null)
        {
            return;
        }

        ITranslationUnit? unit = _abi.Current.FindTranslationUnit(_path);
        if (unit is null)
        {
            return;
        }

        // The functions in this file that have generated tests - the scope of any coverage here.
        var withTests = unit.Functions.Where(fn => _store.Has(fn.Name)).ToList();

        RebuildScopes(withTests);

        var byLine = new Dictionary<int, CoverageState>();
        if (SelectedScope is { TestIndex: { } testIndex, CutName: { } perTestCut })
        {
            // One test's execution path.
            EngineResult<CoverageMap> result =
                await _gateway.GetTestCoverageAsync(perTestCut, testIndex, default).ConfigureAwait(false);
            Merge(byLine, result);
        }
        else
        {
            // Aggregate: the union of every function's coverage.
            foreach (IFunctionSymbol fn in withTests)
            {
                EngineResult<CoverageMap> result =
                    await _gateway.GetCoverageAsync(fn.Name, default).ConfigureAwait(false);
                Merge(byLine, result);
            }
        }

        _dispatcher.Post(() => ApplyCoverage(byLine));

        static void Merge(Dictionary<int, CoverageState> into, EngineResult<CoverageMap> result)
        {
            if (result.IsSuccess && result.Value is { IsInstrumented: true } map)
            {
                foreach ((int line, CoverageState state) in map.Lines)
                {
                    into[line] = state;
                }
            }
        }
    }

    /// <summary>
    /// Rebuilds the scope list from the functions with tests, preserving the current selection.
    /// </summary>
    private void RebuildScopes(IReadOnlyList<IFunctionSymbol> withTests)
    {
        var scopes = new List<CoverageScope> { CoverageScope.Aggregate };
        foreach (IFunctionSymbol fn in withTests)
        {
            IReadOnlyList<Core.Engine.TestCaseRef> tests = _store!.For(fn.Name);
            for (int i = 0; i < tests.Count; i++)
            {
                scopes.Add(new CoverageScope($"{fn.Name}: {tests[i].Name}", fn.Name, i));
            }
        }

        // Only rebuild when the set actually changed, so re-selecting the same test does not thrash.
        if (scopes.Count == CoverageScopes.Count &&
            scopes.Zip(CoverageScopes).All(pair => pair.First == pair.Second))
        {
            return;
        }

        CoverageScope? previous = SelectedScope;
        CoverageScopes.Clear();
        foreach (CoverageScope s in scopes)
        {
            CoverageScopes.Add(s);
        }
        OnPropertyChanged(nameof(HasCoverageScopes));

        // Keep the user on the same scope if it still exists; otherwise fall back to the aggregate.
        // Suppressed so this assignment (inside a refresh already) does not launch a second refresh.
        _suppressScopeRefresh = true;
        SelectedScope = CoverageScopes.FirstOrDefault(s => s == previous) ?? CoverageScope.Aggregate;
        _suppressScopeRefresh = false;
    }

    private void ApplyCoverage(IReadOnlyDictionary<int, CoverageState> byLine)
    {
        bool any = false;
        foreach (SourceLine line in Lines)
        {
            line.Coverage = byLine.TryGetValue(line.Number, out CoverageState s) ? s : null;
            any |= line.Coverage is not null;
        }
        HasCoverage = any;
    }

    private static string Load(string? fullPath)
    {
        if (fullPath is null)
        {
            return "This file is no longer available in the open workspace.";
        }

        try
        {
            var info = new FileInfo(fullPath);
            if (!info.Exists)
            {
                return $"'{fullPath}' could not be found.";
            }

            if (info.Length > MaxBytes)
            {
                return $"'{Path.GetFileName(fullPath)}' is too large to display "
                     + $"({info.Length / (1024 * 1024)} MB).";
            }

            return File.ReadAllText(fullPath);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return $"'{Path.GetFileName(fullPath)}' could not be read: {ex.Message}";
        }
    }

    private static string DisplayNameFrom(DocumentKey key)
    {
        string subject = key.SubjectKey;
        int slash = subject.LastIndexOf('/');
        return slash >= 0 && slash < subject.Length - 1 ? subject[(slash + 1)..] : subject;
    }
}
