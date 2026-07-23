using System.Collections.ObjectModel;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Threading;
using CanDoIt.TestStudio.ViewModels.Panes;
using CommunityToolkit.Mvvm.ComponentModel;

namespace CanDoIt.TestStudio.ViewModels.Documents;

/// <summary>
/// The Test Case Editor for ONE function, opened as a document in the centre well (WI-07).
/// </summary>
/// <remarks>
/// <para>
/// SCOPED TO A FUNCTION, not to a test case - matching <see cref="DocumentKey.TestEditor"/> ("one
/// editor per function, never per test case") and matching how VectorCAST scopes test cases under
/// the subprogram they exercise. Keying per case would open a tab per case, which for a function
/// with fourteen boundary tests is unusable.
/// </para>
/// <para>
/// ONE PARAMETER GRID, NOT THREE LISTS. Input and Expected are columns on the same row, so a
/// parameter that is driven but never checked is visibly different from one that is verified. The
/// first version of this editor rendered three separate collections and lost that distinction -
/// which is the one a reviewer is auditing. See <see cref="ParameterRow"/>.
/// </para>
/// <para>
/// THREADING: <see cref="GeneratedTestStore.Changed"/> may arrive on any thread (a gateway
/// continuation), and the bound collections are WPF-bound. Every mutation goes through the
/// dispatcher.
/// </para>
/// </remarks>
public sealed partial class TestEditorDocumentViewModel : ObservableObject, IDocument
{
    /// <summary>Group heading for the unit's globals, as VectorCAST names it.</summary>
    private const string GlobalsGroup = "<<GLOBAL>>";

    /// <summary>Group heading for the dependencies this test stubs.</summary>
    private const string StubsGroup = "<<STUBS>>";

    private readonly GeneratedTestStore _store;
    private readonly IUiDispatcher _dispatcher;

    /// <summary>Creates the editor for <paramref name="cutName"/>.</summary>
    public TestEditorDocumentViewModel(
        DocumentKey key, string cutName, GeneratedTestStore store, IUiDispatcher dispatcher)
    {
        Key = key;
        CutName = cutName ?? throw new ArgumentNullException(nameof(cutName));
        _store = store ?? throw new ArgumentNullException(nameof(store));
        _dispatcher = dispatcher ?? throw new ArgumentNullException(nameof(dispatcher));

        Title = string.IsNullOrEmpty(cutName) ? "Test Editor" : cutName;

        _store.Changed += OnStoreChanged;
        Reload();
    }

    /// <inheritdoc />
    public DocumentKey Key { get; }

    /// <inheritdoc />
    public string Title { get; }

    /// <summary>The function whose tests this editor shows.</summary>
    public string CutName { get; }

    /// <summary>Every test case generated for this function.</summary>
    public ObservableCollection<TestCaseRef> Cases { get; } = [];

    /// <summary>The case whose values are shown, or null when the function has none.</summary>
    [ObservableProperty]
    private TestCaseRef? _selectedCase;

    /// <summary>
    /// The parameter grid for the selected case: one row per parameter, global, stub and the
    /// return value, with Input and Expected side by side.
    /// </summary>
    public ObservableCollection<ParameterRow> Parameters { get; } = [];

    /// <summary>Shown instead of the grid when there is nothing to show.</summary>
    public string EmptyStateMessage =>
        Cases.Count == 0
            ? $"No tests have been generated for {CutName} yet."
            : "Select a test case to see its values.";

    /// <summary>Whether any case exists to display.</summary>
    public bool HasCases => Cases.Count > 0;

    // ---- the selected case, in engineer's vocabulary ------------------------------------------

    /// <summary>Who owns this test - and what regeneration will do to it.</summary>
    public string Ownership =>
        SelectedCase is null ? string.Empty : TestDisplay.Ownership(SelectedCase.Origin);

    /// <summary>Where the expected values came from.</summary>
    public string Expectation =>
        SelectedCase is null ? string.Empty : TestDisplay.Expectation(SelectedCase.OracleKind);

    /// <summary>What determines this test's outcome.</summary>
    public string Determinism =>
        SelectedCase is null ? string.Empty : TestDisplay.Determinism(SelectedCase.OracleClass);

    /// <summary>The last execution outcome, as a short badge.</summary>
    public string Verdict =>
        SelectedCase is null ? string.Empty : TestDisplay.Verdict(SelectedCase.LastResult);

    /// <summary>True when the last run passed - drives the green badge.</summary>
    public bool Passed => SelectedCase is { LastResult: TestVerdict.Pass };

    /// <summary>True when the last run failed or errored.</summary>
    public bool Failed => SelectedCase is { LastResult: TestVerdict.Fail or TestVerdict.Error };

    /// <summary>WHY this test exists - the requirement or gap it closes.</summary>
    public string Justification => SelectedCase?.Justification ?? string.Empty;

    /// <summary>WHY the oracle was classified as it was.</summary>
    public string OracleReason => SelectedCase?.OracleReason ?? string.Empty;

    /// <summary>The requirements this case is linked to.</summary>
    public ObservableCollection<string> Requirements { get; } = [];

    /// <summary>Whether the selected case links any requirements - drives the section's visibility.</summary>
    public bool HasRequirements => Requirements.Count > 0;

    /// <summary>The category the strategy assigned - boundary, enum-case, null-handling.</summary>
    public string Category => SelectedCase?.Category ?? string.Empty;

    /// <summary>
    /// Set when the selected test is switched off. Surfaced so the editor can say so plainly - a
    /// disabled test that looked identical to an enabled one is how someone ends up trusting a
    /// check that never runs.
    /// </summary>
    public bool IsDisabled => SelectedCase is { Enabled: false };

    /// <inheritdoc />
    /// <remarks>No save path yet: nothing here mutates the model. WI-14..16 change that.</remarks>
    public bool CanSave => false;

    /// <inheritdoc />
    public bool IsDirty => false;

    /// <inheritdoc />
    public void Dispose() => _store.Changed -= OnStoreChanged;

    private void OnStoreChanged(object? sender, EventArgs e) => _dispatcher.Post(Reload);

    /// <summary>Re-reads this function's cases from the store, keeping the selection if it survived.</summary>
    private void Reload()
    {
        // Identity, not position. Reselecting by index would silently move the user to a DIFFERENT
        // test whenever regeneration inserted or removed one - which is precisely the defect
        // stable keys exist to fix.
        string? previous = SelectedCase?.StableKey;

        Cases.Clear();
        foreach (TestCaseRef test in _store.For(CutName))
        {
            Cases.Add(test);
        }

        SelectedCase =
            (previous is not null
                ? Cases.FirstOrDefault(c => string.Equals(c.StableKey, previous, StringComparison.Ordinal))
                : null)
            ?? Cases.FirstOrDefault();

        OnPropertyChanged(nameof(HasCases));
        OnPropertyChanged(nameof(EmptyStateMessage));
    }

    partial void OnSelectedCaseChanged(TestCaseRef? value)
    {
        Parameters.Clear();
        Requirements.Clear();

        if (value is not null)
        {
            foreach (ParameterRow row in Build(value))
            {
                Parameters.Add(row);
            }

            foreach (string requirement in value.Requirements)
            {
                Requirements.Add(requirement);
            }
        }

        OnPropertyChanged(nameof(Ownership));
        OnPropertyChanged(nameof(Expectation));
        OnPropertyChanged(nameof(Determinism));
        OnPropertyChanged(nameof(Verdict));
        OnPropertyChanged(nameof(Passed));
        OnPropertyChanged(nameof(Failed));
        OnPropertyChanged(nameof(Justification));
        OnPropertyChanged(nameof(OracleReason));
        OnPropertyChanged(nameof(Category));
        OnPropertyChanged(nameof(HasRequirements));
        OnPropertyChanged(nameof(IsDisabled));
        OnPropertyChanged(nameof(EmptyStateMessage));
    }

    /// <summary>
    /// Builds the flattened parameter grid for one case.
    /// </summary>
    /// <remarks>
    /// Order follows the observed layout: context first (globals, stubs), then the subprogram under
    /// test, so the reader moves from environment to subject. The return value is the LAST row of
    /// the subject group, because it is the subject's own output.
    /// </remarks>
    private List<ParameterRow> Build(TestCaseRef test)
    {
        var rows = new List<ParameterRow>();

        // Expected globals, indexed so a global that is both driven AND checked occupies ONE row.
        var expectedGlobals = new Dictionary<string, long>(StringComparer.Ordinal);
        foreach (ExpectedGlobalRef g in test.ExpectedGlobals)
        {
            expectedGlobals[g.Name] = g.Value;
        }

        List<TestInputRef> globals = [.. test.Inputs.Where(i => i.IsGlobal)];
        List<TestInputRef> parameters = [.. test.Inputs.Where(i => !i.IsGlobal)];

        // Globals the CUT reads or writes. A global that is only EXPECTED still gets a row: the
        // fact that nothing drives it is information, not an omission.
        var globalNames = new HashSet<string>(globals.Select(g => g.Target), StringComparer.Ordinal);
        foreach (string name in expectedGlobals.Keys)
        {
            globalNames.Add(name);
        }

        if (globalNames.Count > 0)
        {
            var group = new ParameterRow(GlobalsGroup, string.Empty, 0) { IsGroup = true };
            rows.Add(group);
            foreach (string name in globalNames.OrderBy(n => n, StringComparer.Ordinal))
            {
                TestInputRef driven = globals.FirstOrDefault(g => g.Target == name);
                bool isDriven = globals.Any(g => g.Target == name);
                rows.Add(new ParameterRow(name, driven.TypeText ?? string.Empty, 1)
                {
                    InputValue = isDriven ? driven.Value : string.Empty,
                    ExpectedValue = expectedGlobals.TryGetValue(name, out long v)
                        ? v.ToString()
                        : string.Empty,
                    Role = isDriven ? driven.Role : ParameterRole.Unknown,
                    AllowedValues = isDriven ? driven.AllowedValues : [],
                    Note = "global",
                });
            }
        }

        // Stubs: what the dependency returns (an input to the CUT) and how often it must be called
        // (an expectation about the CUT). The two genuinely belong in the two columns.
        if (test.Stubs.Count > 0)
        {
            var group = new ParameterRow(StubsGroup, string.Empty, 0) { IsGroup = true };
            rows.Add(group);
            foreach (TestStubRef stub in test.Stubs)
            {
                rows.Add(new ParameterRow(stub.Name, "stub", 1)
                {
                    InputValue = stub.ConfigureReturn ? stub.ReturnValue.ToString() : string.Empty,
                    ExpectedValue = stub.ExpectCalled ? stub.ExpectedCallCount.ToString() : string.Empty,
                    Role = ParameterRole.Scalar,
                    Note = stub.ConfigureReturn
                        ? (stub.ExpectCalled ? "returns / expected call count" : "returns")
                        : "return not configured",
                });
            }
        }

        // The subprogram under test, highlighted.
        var subject = new ParameterRow(test.Cut, string.Empty, 0) { IsGroup = true, IsSubject = true };
        rows.Add(subject);

        foreach (TestInputRef p in parameters)
        {
            rows.Add(new ParameterRow(p.Target, p.TypeText, 1)
            {
                InputValue = p.Value,
                Role = p.Role,
                AllowedValues = p.AllowedValues,
                Note = RoleNote(p.Role),
            });
        }

        // The return value is an EXPECTATION and is shown even when absent. Hiding the row would
        // make a test that checks nothing look identical to one that checks its result - which is
        // the whole question of whether the suite means anything.
        rows.Add(new ParameterRow("return", string.Empty, 1)
        {
            ExpectedValue = test.HasExpectedReturn ? test.ExpectedReturn.ToString() : string.Empty,
            Role = ParameterRole.Scalar,
            Note = test.HasExpectedReturn
                ? TestDisplay.Expectation(test.OracleKind)
                : "not recorded",
        });

        return rows;
    }

    /// <summary>A short hint about how a parameter is being exercised.</summary>
    private static string RoleNote(ParameterRole role) => role switch
    {
        ParameterRole.Pointer => "pointer",
        ParameterRole.Enum => "enum",
        ParameterRole.Boolean => "boolean",
        ParameterRole.Struct => "struct",
        ParameterRole.FunctionPtr => "function pointer",
        _ => string.Empty,
    };
}
