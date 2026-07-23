using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.ViewModels;
using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.ViewModels.Documents;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// The Test Case Editor document (WI-07).
/// </summary>
/// <remarks>
/// Scoped to a FUNCTION, matching VectorCAST: test cases live under the subprogram they exercise,
/// and the editor shows the selected one. These assert the behaviour that distinguishes a real
/// editor from the placeholder it replaced - that it resolves at all, that it shows the engine's
/// values, and that it survives regeneration without silently moving the user to a different test.
/// </remarks>
public sealed class TestEditorDocumentTests
{
    private static TestCaseRef Case(
        string name,
        string key,
        TestOrigin origin = TestOrigin.Generated,
        bool enabled = true,
        long expected = 7) =>
        new(1, name, "classify", "boundary", "covers the upper bound",
            TestOracleClass.Automatic, TestOracleKind.Golden, "return is deterministic",
            true, expected, TestVerdict.NotRun, origin, enabled, key,
            [new TestInputRef(false, "value", "int", "101")],
            [new TestStubRef("read_sensor", true, 3, true, 1)],
            [new ExpectedGlobalRef("g_last", 2)],
            ["REQ-0001"]);

    private static (TestEditorDocumentViewModel Doc, GeneratedTestStore Store) NewEditor(
        params TestCaseRef[] cases)
    {
        var store = new GeneratedTestStore();
        store.Set("classify", cases);
        var doc = new TestEditorDocumentViewModel(
            DocumentKey.TestEditor(@"C:\src\classify.c", "classify"),
            "classify", store, new InlineUiDispatcher());
        return (doc, store);
    }

    [Fact]
    public void The_editor_shows_the_functions_cases_and_selects_one()
    {
        (TestEditorDocumentViewModel doc, _) = NewEditor(Case("t1", "k1"), Case("t2", "k2"));

        Assert.Equal(2, doc.Cases.Count);
        Assert.True(doc.HasCases);

        // Lands on something concrete. An editor that opened with nothing selected would show a
        // blank right-hand pane over tests that exist.
        Assert.NotNull(doc.SelectedCase);
        Assert.Equal("classify", doc.Title);
    }

    [Fact]
    public void The_selected_case_shows_one_row_per_parameter_with_input_and_expected()
    {
        (TestEditorDocumentViewModel doc, _) = NewEditor(Case("t1", "k1"));

        // The parameter fed in.
        ParameterRow speed = Assert.Single(doc.Parameters, r => r.Name == "value");
        Assert.Equal("101", speed.InputValue);
        Assert.Equal("int", speed.TypeText);

        // The return is an EXPECTATION: expected column filled, input column empty.
        ParameterRow ret = Assert.Single(doc.Parameters, r => r.Name == "return");
        Assert.Equal("7", ret.ExpectedValue);
        Assert.False(ret.HasInput);

        // A stub's configured return is an input to the CUT; its call count is an expectation.
        ParameterRow stub = Assert.Single(doc.Parameters, r => r.Name == "read_sensor");
        Assert.Equal("3", stub.InputValue);
        Assert.Equal("1", stub.ExpectedValue);

        // WHY the test exists is already generated and persisted; not showing it was pure waste.
        Assert.Equal("covers the upper bound", doc.Justification);
        Assert.Equal("return is deterministic", doc.OracleReason);
    }

    // WI-07-D1: THE REASON THE GRID REPLACED THREE LISTS.
    //
    // A global that is DRIVEN but never CHECKED must be visibly different from one that is verified.
    // With separate input and expected lists both appeared, in different places, and the reader had
    // to match them by name to notice that nothing checks the second one - which is exactly the
    // question a reviewer is auditing.
    [Fact]
    public void A_driven_but_unchecked_value_is_visibly_different_from_a_verified_one()
    {
        TestCaseRef test = Case("t1", "k1") with
        {
            Inputs =
            [
                new TestInputRef(false, "value", "int", "101"),
                new TestInputRef(true, "g_driven_only", "int", "5"),
            ],
            ExpectedGlobals = [new ExpectedGlobalRef("g_checked", 9)],
        };
        (TestEditorDocumentViewModel doc, _) = NewEditor(test);

        ParameterRow drivenOnly = Assert.Single(doc.Parameters, r => r.Name == "g_driven_only");
        Assert.True(drivenOnly.HasInput);
        Assert.False(drivenOnly.HasExpected);      // nothing verifies it - and you can see that

        ParameterRow checkedOnly = Assert.Single(doc.Parameters, r => r.Name == "g_checked");
        Assert.False(checkedOnly.HasInput);
        Assert.True(checkedOnly.HasExpected);
    }

    [Fact]
    public void A_global_that_is_both_driven_and_checked_occupies_one_row()
    {
        TestCaseRef test = Case("t1", "k1") with
        {
            Inputs = [new TestInputRef(true, "g_last", "int", "4")],
            ExpectedGlobals = [new ExpectedGlobalRef("g_last", 2)],
        };
        (TestEditorDocumentViewModel doc, _) = NewEditor(test);

        // One row, both columns. Two rows would make one global look like two things.
        ParameterRow row = Assert.Single(doc.Parameters, r => r.Name == "g_last");
        Assert.Equal("4", row.InputValue);
        Assert.Equal("2", row.ExpectedValue);
    }

    [Fact]
    public void Context_is_grouped_and_the_subprogram_under_test_is_marked()
    {
        (TestEditorDocumentViewModel doc, _) = NewEditor(Case("t1", "k1"));

        Assert.Contains(doc.Parameters, r => r.IsGroup && r.Name == "<<GLOBAL>>");
        Assert.Contains(doc.Parameters, r => r.IsGroup && r.Name == "<<STUBS>>");

        // The subject is highlighted so it is distinguishable from surrounding context.
        ParameterRow subject = Assert.Single(doc.Parameters, r => r.IsSubject);
        Assert.Equal("classify", subject.Name);
    }

    // TYPE-DRIVEN CONTROLS. The editor must pick its control from the ENGINE's classification, not
    // by parsing the type text - a second type system in the UI would disagree with the real one
    // wherever typedefs or profile extensions are involved.
    [Fact]
    public void An_enum_parameter_offers_a_closed_set_of_engine_supplied_values()
    {
        TestCaseRef test = Case("t1", "k1") with
        {
            Inputs =
            [
                new TestInputRef(false, "mode", "LockMode_t", "MANUAL_LOCK", ParameterRole.Enum,
                [
                    new RecommendedValueRef("AUTO_LOCK", "enum-case", "one case per enumerator"),
                    new RecommendedValueRef("MANUAL_LOCK", "enum-case", "one case per enumerator"),
                ]),
            ],
        };
        (TestEditorDocumentViewModel doc, _) = NewEditor(test);

        ParameterRow mode = Assert.Single(doc.Parameters, r => r.Name == "mode");
        Assert.Equal(ParameterRole.Enum, mode.Role);
        Assert.True(mode.HasClosedValueSet);       // a dropdown, not free text
        Assert.Equal(["AUTO_LOCK", "MANUAL_LOCK"], mode.ValueChoices);
    }

    [Fact]
    public void An_integers_boundary_values_are_suggestions_not_a_closed_set()
    {
        TestCaseRef test = Case("t1", "k1") with
        {
            Inputs =
            [
                new TestInputRef(false, "speed", "int", "101", ParameterRole.Scalar,
                [
                    new RecommendedValueRef("100", "boundary", "at the limit"),
                    new RecommendedValueRef("101", "boundary", "just past the limit"),
                ]),
            ],
        };
        (TestEditorDocumentViewModel doc, _) = NewEditor(test);

        ParameterRow speed = Assert.Single(doc.Parameters, r => r.Name == "speed");

        // Restricting an int to the three values the strategy happened to pick would stop an
        // engineer testing the value they actually care about.
        Assert.False(speed.HasClosedValueSet);
        Assert.True(speed.HasSuggestions);
    }

    [Fact]
    public void A_case_with_no_recorded_return_says_so_rather_than_hiding_the_row()
    {
        TestCaseRef noOracle = Case("t1", "k1") with
        {
            HasExpectedReturn = false,
            OracleKind = TestOracleKind.None,
        };
        (TestEditorDocumentViewModel doc, _) = NewEditor(noOracle);

        // Hiding the row would make a test that checks nothing look identical to one that checks
        // its result - the difference being the entire question of whether the suite means anything.
        ParameterRow row = Assert.Single(doc.Parameters, r => r.Name == "return");
        Assert.False(row.HasExpected);
        Assert.Equal("not recorded", row.Note);
    }

    [Fact]
    public void Ownership_is_shown_so_an_engineer_knows_what_regeneration_will_do()
    {
        (TestEditorDocumentViewModel doc, _) = NewEditor(Case("t1", "k1", TestOrigin.Edited));

        Assert.Equal("Edited - your changes are preserved when regenerated", doc.Ownership);
    }

    [Fact]
    public void A_disabled_test_is_visibly_disabled()
    {
        (TestEditorDocumentViewModel doc, _) = NewEditor(Case("t1", "k1", enabled: false));

        // A disabled test that looked identical to an enabled one is how someone ends up trusting
        // a check that never runs.
        Assert.True(doc.IsDisabled);
    }

    [Fact]
    public void Regeneration_keeps_the_user_on_the_same_test_by_identity_not_position()
    {
        (TestEditorDocumentViewModel doc, GeneratedTestStore store) =
            NewEditor(Case("t1", "k1"), Case("t2", "k2"));

        doc.SelectedCase = doc.Cases.First(c => c.StableKey == "k2");

        // Regeneration inserts a new case BEFORE the selected one, shifting its position.
        store.Set("classify", [Case("t0", "k0"), Case("t1", "k1"), Case("t2", "k2")]);

        // THE assertion. Reselecting by index would silently move the user to a different test -
        // the exact defect stable keys exist to fix, and one they would likely not notice.
        Assert.Equal("k2", doc.SelectedCase?.StableKey);
    }

    [Fact]
    public void A_case_that_no_longer_exists_falls_back_rather_than_leaving_a_stale_selection()
    {
        (TestEditorDocumentViewModel doc, GeneratedTestStore store) =
            NewEditor(Case("t1", "k1"), Case("t2", "k2"));

        doc.SelectedCase = doc.Cases.First(c => c.StableKey == "k2");
        store.Set("classify", [Case("t1", "k1")]);   // k2 is gone

        Assert.Equal("k1", doc.SelectedCase?.StableKey);
    }

    [Fact]
    public void A_function_with_no_tests_explains_itself_instead_of_showing_a_blank_pane()
    {
        (TestEditorDocumentViewModel doc, _) = NewEditor();

        Assert.False(doc.HasCases);
        Assert.Null(doc.SelectedCase);
        Assert.Contains("classify", doc.EmptyStateMessage);
    }

    [Fact]
    public void The_factory_owns_the_TestEditor_kind_and_recovers_the_function_from_the_key()
    {
        var store = new GeneratedTestStore();
        store.Set("classify", [Case("t1", "k1")]);
        var factory = new TestEditorDocumentFactory(store, new InlineUiDispatcher());

        Assert.True(factory.CanCreate(DocumentKind.TestEditor));
        Assert.False(factory.CanCreate(DocumentKind.FunctionSource));

        // The key is all a session-restored document has to go on, so the function name must be
        // recoverable from it alone.
        IDocument doc = factory.Create(DocumentKey.TestEditor(@"C:\src\classify.c", "classify"));
        var editor = Assert.IsType<TestEditorDocumentViewModel>(doc);
        Assert.Equal("classify", editor.CutName);
        Assert.Single(editor.Cases);
    }

    [Fact]
    public void Disposing_the_editor_stops_it_listening_to_the_store()
    {
        (TestEditorDocumentViewModel doc, GeneratedTestStore store) = NewEditor(Case("t1", "k1"));
        doc.Dispose();

        store.Set("classify", [Case("t1", "k1"), Case("t2", "k2")]);

        // A disposed document that kept rebuilding its bound collections would keep a closed tab
        // alive and, worse, touch WPF collections after teardown.
        Assert.Single(doc.Cases);
    }
}
