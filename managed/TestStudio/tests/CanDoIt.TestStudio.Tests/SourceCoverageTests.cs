using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.ViewModels;
using CanDoIt.TestStudio.ViewModels.Documents;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// The source view folds the coverage map onto its lines - the data half of the overlay. The colour
/// is a view concern (verified by eye); that each line receives the RIGHT state is verified here.
/// </summary>
public sealed class SourceCoverageTests
{
    private sealed class StubAbiProvider(IAbiSnapshot snapshot) : IAbiProvider
    {
        public IAbiSnapshot Current { get; } = snapshot;
        public event EventHandler? Changed { add { } remove { } }
        public void Dispose() { }
    }

    // A gateway with a whole-function (aggregate) map and a distinct per-test map, so a test can
    // tell "All tests" apart from a single test's execution path.
    private sealed class CoverageGateway(CoverageMap aggregate, CoverageMap? perTest = null) : IEngineGateway
    {
        public Task<EngineResult<CoverageMap>> GetCoverageAsync(string cutName, CancellationToken ct) =>
            Task.FromResult(EngineResult<CoverageMap>.Ok(aggregate, Guid.NewGuid(), TimeSpan.Zero));
        public Task<EngineResult<CoverageMap>> GetTestCoverageAsync(string cutName, int testIndex, CancellationToken ct) =>
            Task.FromResult(EngineResult<CoverageMap>.Ok(perTest ?? aggregate, Guid.NewGuid(), TimeSpan.Zero));

        public Task<EngineResult<EngineDescription>> DescribeAsync(CancellationToken ct) => throw new NotSupportedException();
        public Task<EngineResult<IReadOnlyList<CompilerProfileRef>>> GetProfilesAsync(CancellationToken ct) => throw new NotSupportedException();
        public Task<EngineResult<IReadOnlyList<ExecutionBackendRef>>> GetBackendsAsync(CancellationToken ct) => throw new NotSupportedException();
        public Task<EngineResult<AnalysisReport>> AnalyzeAsync(AnalysisRequest r, CancellationToken ct) => throw new NotSupportedException();
        public Task<EngineResult<TestGenerationResult>> GenerateTestsAsync(GenerateTestsRequest r, CancellationToken ct) => throw new NotSupportedException();
        public Task<EngineResult<TestRunResult>> RunTestsAsync(RunTestsRequest r, CancellationToken ct) => throw new NotSupportedException();
        public Task<EngineResult<BaselineResult>> RecordBaselineAsync(RecordBaselineRequest r, CancellationToken ct) => throw new NotSupportedException();
    }

    [Fact]
    public void The_source_view_splits_a_file_into_numbered_lines()
    {
        string path = Path.Combine(Path.GetTempPath(), "cdi_src_" + Guid.NewGuid().ToString("N") + ".c");
        File.WriteAllText(path, "int f(int x){\r\n    return x;\r\n}\r\n");
        try
        {
            var vm = new SourceDocumentViewModel(DocumentKey.FunctionSource(path), path);
            Assert.Equal(4, vm.Lines.Count);               // three lines + the trailing empty
            Assert.Equal(1, vm.Lines[0].Number);
            Assert.Equal("int f(int x){", vm.Lines[0].Text);   // CRLF normalised, no stray \r
            Assert.Equal("    return x;", vm.Lines[1].Text);
        }
        finally { File.Delete(path); }
    }

    [Fact]
    public void Measured_coverage_colours_the_right_lines_and_leaves_others_unpainted()
    {
        string path = Path.Combine(Path.GetTempPath(), "cdi_srccov_" + Guid.NewGuid().ToString("N") + ".c");
        File.WriteAllText(path, "int f(int x){\n    if (x > 0) return 1;\n    return 0;\n}\n");
        try
        {
            // Analysis knows one function 'f' in this file.
            var fn = new FunctionSymbol("f", "int", [], new SourceLocation(path, 1));
            var abi = new StubAbiProvider(new AbiSnapshot([new TranslationUnit("f.c", path, [fn])]));

            // The store says 'f' has tests, so the view asks for its coverage.
            var store = new GeneratedTestStore();
            store.Set("f", [new TestCaseRef(
                1, "t1", "f", "boundary", "", TestOracleClass.Automatic, TestOracleKind.None, "",
                false, 0, TestVerdict.NotRun, TestOrigin.Generated, true, "k1", [], [], [], [])]);

            // Coverage: line 2 fully covered, line 3 uncovered.
            CoverageMap map = CoverageMap.Build([new CoverageProbe(2, true), new CoverageProbe(3, false)]);
            var gateway = new CoverageGateway(map);

            var vm = new SourceDocumentViewModel(
                DocumentKey.FunctionSource(path), path, gateway, store, abi, new InlineUiDispatcher());

            // With synchronous fakes + the inline dispatcher, the reactive refresh has completed.
            Assert.True(vm.HasCoverage);
            Assert.Equal(CoverageState.Covered, vm.Lines[1].Coverage);    // line 2
            Assert.Equal(CoverageState.Uncovered, vm.Lines[2].Coverage);  // line 3
            Assert.Null(vm.Lines[0].Coverage);                            // line 1 had no probe
        }
        finally { File.Delete(path); }
    }

    [Fact]
    public void Selecting_a_test_scope_shows_that_test_s_execution_path_not_the_whole_function()
    {
        string path = Path.Combine(Path.GetTempPath(), "cdi_scope_" + Guid.NewGuid().ToString("N") + ".c");
        File.WriteAllText(path, "int f(int x){\n    if (x > 0) return 1;\n    return 0;\n}\n");
        try
        {
            var fn = new FunctionSymbol("f", "int", [], new SourceLocation(path, 1));
            var abi = new StubAbiProvider(new AbiSnapshot([new TranslationUnit("f.c", path, [fn])]));

            var store = new GeneratedTestStore();
            store.Set("f",
            [
                new TestCaseRef(1, "t_pos", "f", "boundary", "", TestOracleClass.Automatic,
                    TestOracleKind.None, "", false, 0, TestVerdict.NotRun, TestOrigin.Generated, true, "k1", [], [], [], []),
                new TestCaseRef(2, "t_zero", "f", "boundary", "", TestOracleClass.Automatic,
                    TestOracleKind.None, "", false, 0, TestVerdict.NotRun, TestOrigin.Generated, true, "k2", [], [], [], []),
            ]);

            // Aggregate: both lines covered. A single test: only line 2 (its path).
            CoverageMap aggregate = CoverageMap.Build([new CoverageProbe(2, true), new CoverageProbe(3, true)]);
            CoverageMap oneTest = CoverageMap.Build([new CoverageProbe(2, true), new CoverageProbe(3, false)]);
            var gateway = new CoverageGateway(aggregate, oneTest);

            var vm = new SourceDocumentViewModel(
                DocumentKey.FunctionSource(path), path, gateway, store, abi, new InlineUiDispatcher());

            // The scope list is: All tests + one per test.
            Assert.True(vm.HasCoverageScopes);
            Assert.Equal(3, vm.CoverageScopes.Count);                 // aggregate + 2 tests
            Assert.Equal("All tests", vm.CoverageScopes[0].Label);
            Assert.Equal("f: t_pos", vm.CoverageScopes[1].Label);

            // Aggregate (default): both lines covered.
            Assert.Equal(CoverageState.Covered, vm.Lines[2].Coverage);

            // Select a single test: the overlay switches to THAT test's path - line 3 uncovered.
            vm.SelectedScope = vm.CoverageScopes[1];
            Assert.Equal(CoverageState.Uncovered, vm.Lines[2].Coverage);  // line 3 not in this test's path
        }
        finally { File.Delete(path); }
    }

    [Fact]
    public void Selecting_a_test_case_in_the_tree_drives_the_overlay_without_touching_the_dropdown()
    {
        string path = Path.Combine(Path.GetTempPath(), "cdi_sel_" + Guid.NewGuid().ToString("N") + ".c");
        File.WriteAllText(path, "int f(int x){\n    if (x > 0) return 1;\n    return 0;\n}\n");
        try
        {
            var fn = new FunctionSymbol("f", "int", [], new SourceLocation(path, 1));
            var abi = new StubAbiProvider(new AbiSnapshot([new TranslationUnit("f.c", path, [fn])]));

            var t0 = new TestCaseRef(1, "t_pos", "f", "boundary", "", TestOracleClass.Automatic,
                TestOracleKind.None, "", false, 0, TestVerdict.NotRun, TestOrigin.Generated, true, "k1", [], [], [], []);
            var t1 = new TestCaseRef(2, "t_zero", "f", "boundary", "", TestOracleClass.Automatic,
                TestOracleKind.None, "", false, 0, TestVerdict.NotRun, TestOrigin.Generated, true, "k2", [], [], [], []);
            var store = new GeneratedTestStore();
            store.Set("f", [t0, t1]);

            CoverageMap aggregate = CoverageMap.Build([new CoverageProbe(2, true), new CoverageProbe(3, true)]);
            CoverageMap oneTest = CoverageMap.Build([new CoverageProbe(2, true), new CoverageProbe(3, false)]);
            var gateway = new CoverageGateway(aggregate, oneTest);

            var selection = new SelectionContext();
            var vm = new SourceDocumentViewModel(
                DocumentKey.FunctionSource(path), path, gateway, store, abi, new InlineUiDispatcher(), selection);

            // Aggregate to begin with: line 3 covered.
            Assert.Equal(CoverageState.Covered, vm.Lines[2].Coverage);

            // Select the SECOND test case in the tree (not via the dropdown). The overlay follows.
            selection.Set(new Selection(SelectedKind.Test, t1));
            Assert.Equal("f: t_zero", vm.SelectedScope!.Label);
            Assert.Equal(CoverageState.Uncovered, vm.Lines[2].Coverage);   // that test's path

            // Selecting the FUNCTION returns to the aggregate.
            selection.Set(new Selection(SelectedKind.Function, fn));
            Assert.Equal(CoverageScope.Aggregate, vm.SelectedScope);
            Assert.Equal(CoverageState.Covered, vm.Lines[2].Coverage);
        }
        finally { File.Delete(path); }
    }
}
