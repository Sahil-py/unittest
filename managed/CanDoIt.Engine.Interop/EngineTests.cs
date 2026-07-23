using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

namespace CanDoIt.Engine.Interop
{
    /// <summary>Why an oracle is what it is (M8 classification).</summary>
    public enum OracleClass { Automatic = 0, StubDriven, UserRequired, Unknown }

    /// <summary>What the expectation is anchored to. Golden catches CHANGE, not correctness.</summary>
    public enum OracleKind { None = 0, Golden, User, Specification }

    public enum TestResult { NotRun = 0, Pass, Fail, Error, Skipped }

    /// <summary>Who owns a test case - and therefore what regeneration will do to it.</summary>
    public enum TestOrigin { Generated = 0, Edited, Manual }

    /// <summary>A parameter or global driven by a test.</summary>
    public sealed class EngineTestInput
    {
        /// <summary>False = parameter, true = global.</summary>
        public bool   IsGlobal { get; internal set; }
        public string Target   { get; internal set; }
        public string TypeText { get; internal set; }
        public string Value    { get; internal set; }
    }

    /// <summary>How one stub behaves for one test, and what is expected of it.</summary>
    public sealed class EngineTestStub
    {
        public string Name { get; internal set; }
        public bool   ConfigureReturn { get; internal set; }
        public long   ReturnValue { get; internal set; }
        public bool   ExpectCalled { get; internal set; }
        public long   ExpectedCallCount { get; internal set; }
    }

    public sealed class EngineExpectedGlobal
    {
        public string Name  { get; internal set; }
        public long   Value { get; internal set; }
    }

    /// <summary>
    /// One canonical test case, exactly as the engine models it. This is what the parameter
    /// tree renders: INPUTS (params + globals), STUB RETURNS / EXPECTED CALL COUNTS, and
    /// EXPECTED OUTPUT (return + globals).
    /// </summary>
    public sealed class EngineTest
    {
        public int    Id   { get; internal set; }
        public string Name { get; internal set; }
        public string Cut  { get; internal set; }
        /// <summary>Strategy category, e.g. "boundary", "null-handling".</summary>
        public string Category { get; internal set; }
        /// <summary>WHY this test exists / which gap it closes.</summary>
        public string Justification { get; internal set; }

        public OracleClass OracleClass { get; internal set; }
        public OracleKind  OracleKind  { get; internal set; }
        /// <summary>WHY the oracle was classified this way.</summary>
        public string OracleReason { get; internal set; }

        /// <summary>Who owns this test: what regeneration will do to it.</summary>
        public TestOrigin Origin { get; internal set; }

        /// <summary>
        /// False when the test is switched off. A disabled test still appears and is reported as
        /// skipped - it is never dropped, so the total does not shrink when a check is turned off.
        /// </summary>
        public bool Enabled { get; internal set; } = true;

        /// <summary>Content-derived identity that survives regeneration. Name and Id do not.</summary>
        public string StableKey { get; internal set; }

        /// <summary>Assigned on first edit; wins over StableKey when present.</summary>
        public string Uid { get; internal set; }

        public bool HasExpectedReturn { get; internal set; }
        public long ExpectedReturn    { get; internal set; }
        public TestResult LastResult  { get; internal set; }

        public IReadOnlyList<EngineTestInput> Inputs { get; internal set; } = new List<EngineTestInput>();
        public IReadOnlyList<EngineTestStub> Stubs   { get; internal set; } = new List<EngineTestStub>();
        public IReadOnlyList<EngineExpectedGlobal> ExpectedGlobals { get; internal set; } = new List<EngineExpectedGlobal>();
        public IReadOnlyList<string> Requirements { get; internal set; } = new List<string>();

        public override string ToString() => Name;
    }

    /// <summary>The outcome of running one function's generated tests.</summary>
    /// <remarks>
    /// Counts only. Per-test verdicts live on the test cases themselves (LastResult), which is
    /// where every other surface already reads them from.
    /// </remarks>
    public sealed class EngineRunSummary
    {
        /// <summary>The harness compiled AND executed. False means nothing ran - see Detail.</summary>
        public bool Ran { get; internal set; }

        public int Total { get; internal set; }
        public int Passed { get; internal set; }
        public int Failed { get; internal set; }

        /// <summary>Failures that HAD a golden or user baseline: a behaviour change, not just a fail.</summary>
        public int Regressions { get; internal set; }

        /// <summary>Which backend actually ran it (empty when none could).</summary>
        public string BackendId { get; internal set; } = string.Empty;

        /// <summary>
        /// What happened, verbatim from the backend: a build failure, a timeout, symbols recovered
        /// at link time, or how many tests crashed. Empty on an unremarkable clean run.
        /// </summary>
        public string Detail { get; internal set; } = string.Empty;

        /// <summary>The engine status, so a caller can distinguish "ran and failed" from "could not run".</summary>
        public EngineStatus Status { get; internal set; }

        /// <summary>
        /// MEASURED coverage for this run, or <c>null</c> when coverage was not measured.
        /// </summary>
        /// <remarks>
        /// Null and zero are different answers. "We did not instrument" must never render as "your
        /// tests covered nothing", so the absence is modelled as absence rather than as a zeroed
        /// struct a caller could mistake for a result.
        ///
        /// Declared without a nullable annotation on purpose: this assembly multi-targets net48,
        /// which has no annotations context. The nullability is documented here instead.
        /// </remarks>
        public EngineCoverage Coverage { get; internal set; }

        internal static EngineRunSummary From(in RunSummaryNative n, EngineStatus st) => new()
        {
            Ran         = n.Ran != 0,
            Total       = (int)n.Total,
            Passed      = (int)n.Passed,
            Failed      = (int)n.Failed,
            Regressions = (int)n.Regressions,
            BackendId   = n.BackendId ?? string.Empty,
            Detail      = n.Detail ?? string.Empty,
            Status      = st,
            Coverage    = n.CoverageAvailable != 0 ? EngineCoverage.From(n) : null,
        };
    }

    /// <summary>
    /// Coverage actually achieved by a run: hits over the instrumentation denominators.
    /// </summary>
    /// <remarks>
    /// Distinct from the per-function denominators on a test PLAN, which answer "how many branches
    /// exist". This answers "how many did the tests reach" - the question a user is actually asking.
    ///
    /// Percentages are derived here rather than carried across the boundary: the engine reports
    /// counts, and a count cannot drift from its own ratio.
    /// </remarks>
    public sealed class EngineCoverage
    {
        public int Statements { get; internal set; }
        public int StatementsHit { get; internal set; }
        public int Decisions { get; internal set; }
        public int DecisionsHit { get; internal set; }
        public int Branches { get; internal set; }
        public int BranchesHit { get; internal set; }
        public int Conditions { get; internal set; }
        public int ConditionsHit { get; internal set; }

        // A construct that does not occur is fully covered, not 0% covered - 0/0 is 100%, and
        // reporting it as 0 would make a function with no decisions look untested.
        private static double Pct(int hit, int total) => total == 0 ? 100.0 : 100.0 * hit / total;

        public double StatementPercent => Pct(StatementsHit, Statements);
        public double DecisionPercent => Pct(DecisionsHit, Decisions);
        public double BranchPercent => Pct(BranchesHit, Branches);
        public double ConditionPercent => Pct(ConditionsHit, Conditions);

        internal static EngineCoverage From(in RunSummaryNative n) => new()
        {
            Statements    = (int)n.CoverageStatements,
            StatementsHit = (int)n.CoverageStatementsHit,
            Decisions     = (int)n.CoverageDecisions,
            DecisionsHit  = (int)n.CoverageDecisionsHit,
            Branches      = (int)n.CoverageBranches,
            BranchesHit   = (int)n.CoverageBranchesHit,
            Conditions    = (int)n.CoverageConditions,
            ConditionsHit = (int)n.CoverageConditionsHit,
        };
    }

    public sealed partial class EngineProject
    {
        /// <summary>
        /// Generate test cases for ONE function-under-test. Re-parses the function's unit and
        /// runs the frozen pipeline (plan -> canonical TestCases -> rendered harness). Nothing
        /// is executed. Returns the number of cases (may legitimately be 0 when the strategy
        /// finds no test requirement for a trivial function).
        /// </summary>
        /// <summary>
        /// Ask generation to INSTRUMENT the unit under test, so a later run can report coverage.
        /// </summary>
        /// <remarks>
        /// Must be set BEFORE <see cref="GenerateTests"/>: probes are placed at generation time, so
        /// a harness built without them can never report coverage no matter how it is run.
        ///
        /// Off by default - instrumented code is not the code that ships, and a caller who did not
        /// ask to measure coverage should get the harness they expected.
        /// </remarks>
        public void SetCoverage(bool enabled)
        {
            EngineStatus st = NativeMethods.cdi_project_set_coverage(_handle, enabled ? 1u : 0u);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "Could not set coverage: " + CandoItEngine.Describe(st));
        }

        public int GenerateTests(string unitPath, string cutName)
        {
            EngineStatus st = NativeMethods.cdi_project_generate_tests(_handle, unitPath, cutName, out uint n);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "Could not generate tests for " + cutName + "(): " +
                                              CandoItEngine.Describe(st));
            return (int)n;
        }

        /// <summary>
        /// Compile and EXECUTE the tests already generated for a function, recording each verdict
        /// back into the test cases - so <see cref="GetTests"/> reports a real LastResult
        /// afterwards instead of "not run".
        /// </summary>
        /// <param name="backendId">
        /// Null or empty selects any available backend that can execute. Naming one forces it, and
        /// fails if it is absent or build-only, rather than silently running somewhere else.
        /// </param>
        public EngineRunSummary RunTests(string cutName, string backendId = null)
        {
            var n = new RunSummaryNative { Size = (uint)Marshal.SizeOf<RunSummaryNative>() };
            EngineStatus st = NativeMethods.cdi_project_run_tests(_handle, cutName, backendId, ref n);
            // A run that could not start still carries WHICH backend was tried and WHY, so the
            // summary is returned rather than thrown away with the status code.
            return EngineRunSummary.From(n, st);
        }

        /// <summary>
        /// Record a GOLDEN baseline: run once and store each case's observed return value, stub
        /// call counts and written globals as its expected values.
        /// </summary>
        /// <remarks>
        /// NEVER call this automatically. Recording declares "what this code does now is what it
        /// SHOULD do" - an engineering judgement about code believed correct. Recording against a
        /// defective CUT makes the defect the reference. A golden oracle detects CHANGE, not
        /// incorrectness.
        /// </remarks>
        public EngineRunSummary RecordGolden(string cutName, string backendId = null)
        {
            var n = new RunSummaryNative { Size = (uint)Marshal.SizeOf<RunSummaryNative>() };
            EngineStatus st = NativeMethods.cdi_project_record_golden(_handle, cutName, backendId, ref n);
            return EngineRunSummary.From(n, st);
        }

        /// <summary>
        /// Import a baseline saved by <c>SaveTests</c> onto the CURRENTLY generated tests, so
        /// regenerated tests can be verified against expectations captured before the source
        /// changed. Cases are matched by their INPUTS, never by name or index.
        /// </summary>
        public EngineRunSummary LoadGolden(string cutName, string path)
        {
            var n = new RunSummaryNative { Size = (uint)Marshal.SizeOf<RunSummaryNative>() };
            EngineStatus st = NativeMethods.cdi_project_load_golden(_handle, cutName, path, ref n);
            return EngineRunSummary.From(n, st);
        }

        /// <summary>Test cases generated for a function (empty if none were generated).</summary>
        public IReadOnlyList<EngineTest> GetTests(string cutName)
        {
            var list = new List<EngineTest>();
            if (NativeMethods.cdi_project_get_test_count(_handle, cutName, out uint count) != EngineStatus.Ok)
                return list;
            for (uint i = 0; i < count; i++)
            {
                var n = new TestInfoNative();

                // DECLARE OUR SIZE. The engine writes only as far as this says, so leaving it zero
                // marks us as a caller from before the minor-22 fields existed and the engine
                // correctly declines to write them. The failure would be silent and inverted:
                // Enabled would read 0 and EVERY test would appear switched off.
                n.Size = (uint)Marshal.SizeOf(typeof(TestInfoNative));

                if (NativeMethods.cdi_project_get_test(_handle, cutName, i, ref n) != EngineStatus.Ok) continue;

                var inputs = new List<EngineTestInput>((int)n.InputCount);
                for (uint k = 0; k < n.InputCount; k++)
                {
                    var v = new TestInputNative();
                    if (NativeMethods.cdi_project_get_test_input(_handle, cutName, i, k, ref v) != EngineStatus.Ok) continue;
                    inputs.Add(new EngineTestInput { IsGlobal = v.Kind != 0, Target = v.Target, TypeText = v.TypeText, Value = v.Value });
                }
                var stubs = new List<EngineTestStub>((int)n.StubCount);
                for (uint k = 0; k < n.StubCount; k++)
                {
                    var v = new TestStubNative();
                    if (NativeMethods.cdi_project_get_test_stub(_handle, cutName, i, k, ref v) != EngineStatus.Ok) continue;
                    stubs.Add(new EngineTestStub
                    {
                        Name = v.Name, ConfigureReturn = v.ConfigureReturn != 0, ReturnValue = v.ReturnValue,
                        ExpectCalled = v.ExpectCalled != 0, ExpectedCallCount = v.ExpectedCallCount,
                    });
                }
                var globals = new List<EngineExpectedGlobal>((int)n.ExpectedGlobalCount);
                for (uint k = 0; k < n.ExpectedGlobalCount; k++)
                {
                    var v = new TestExpectedGlobalNative();
                    if (NativeMethods.cdi_project_get_test_expected_global(_handle, cutName, i, k, ref v) != EngineStatus.Ok) continue;
                    globals.Add(new EngineExpectedGlobal { Name = v.Name, Value = v.Value });
                }
                var reqs = new List<string>((int)n.RequirementCount);
                for (uint k = 0; k < n.RequirementCount; k++)
                {
                    var v = new NameInfoNative();
                    if (NativeMethods.cdi_project_get_test_requirement(_handle, cutName, i, k, ref v) != EngineStatus.Ok) continue;
                    reqs.Add(v.Name);
                }

                list.Add(new EngineTest
                {
                    Id = (int)n.Id, Name = n.Name, Cut = n.Cut, Category = n.Category,
                    Justification = n.Justification, OracleReason = n.OracleReason,
                    OracleClass = (OracleClass)Math.Min(n.OracleClass, 3),
                    OracleKind = (OracleKind)Math.Min(n.OracleKind, 3),
                    LastResult = (TestResult)Math.Min(n.LastResult, 4),
                    Origin = (TestOrigin)Math.Min(n.Origin, 2),
                    Enabled = n.Enabled != 0,
                    StableKey = n.StableKey, Uid = n.Uid,
                    HasExpectedReturn = n.HasExpectedReturn != 0, ExpectedReturn = n.ExpectedReturn,
                    Inputs = inputs, Stubs = stubs, ExpectedGlobals = globals, Requirements = reqs,
                });
            }
            return list;
        }

        /// <summary>The rendered harness for a function - a RENDERING of the model, ready to build.</summary>
        public string GetHarness(string cutName)
        {
            if (NativeMethods.cdi_project_get_test_harness(_handle, cutName, null, 0, out uint size) != EngineStatus.Ok || size == 0)
                return "";
            var sb = new StringBuilder((int)size);
            if (NativeMethods.cdi_project_get_test_harness(_handle, cutName, sb, size, out _) != EngineStatus.Ok)
                return "";
            return sb.ToString();
        }

        /// <summary>Persist the generated TestProject for a function as canonical JSON.</summary>
        public void SaveTests(string cutName, string path)
        {
            EngineStatus st = NativeMethods.cdi_project_save_tests(_handle, cutName, path);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "Could not save tests for " + cutName + "(): " + CandoItEngine.Describe(st));
        }
    }
}
