using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Engine;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Verifies the gateway's contract without a native engine present: serialisation, boundary
/// cancellation, failure classification, tracing and shutdown.
/// </summary>
/// <remarks>
/// Everything here runs against a substituted <see cref="IEngineSession"/>, which is why the
/// seam exists - the pipeline is provable on any machine, including CI with no Engine.dll.
/// </remarks>
[Collection(EngineCollection.Name)]
public sealed class EngineGatewayTests
{
    private static readonly EngineDescription SampleDescription =
        new(Ready: true, AbiVersion: "1.9", EngineVersion: "test", BuildConfig: "debug",
            ProfileCount: 2, BackendCount: 3);

    private sealed class FakeSession : IEngineSession
    {
        public int DescribeCalls;
        public bool Disposed;
        public Action? OnDescribe;

        public string AbiVersion => "1.9";

        public EngineDescription Describe()
        {
            DescribeCalls++;
            OnDescribe?.Invoke();
            return SampleDescription;
        }

        public IReadOnlyList<CompilerProfileRef> GetProfiles() =>
            [new("standard-c", "Standard C"), new("tasking/tc1.8", "TASKING TriCore")];

        public IReadOnlyList<ExecutionBackendRef> GetBackends() =>
            [new("host-msvc", "Host (MSVC)", "19.0", true,
                BackendCapability.Build | BackendCapability.Execute)];

        public Core.Abi.AnalysisReport Analyze(AnalysisRequest request) =>
            new(new Core.Abi.AbiSnapshot([
                    new Core.Abi.TranslationUnit("fake.c", "fake.c", [])
                ]),
                Core.Abi.DiagnosticSummary.None);

        public TestGenerationResult GenerateTests(GenerateTestsRequest request) =>
            new(request.CutName, []);

        public TestRunResult RunTests(RunTestsRequest request) =>
            new(request.CutName, true, 0, 0, 0, 0, "fake", string.Empty, []);

        public BaselineResult RecordBaseline(RecordBaselineRequest request) =>
            new(request.CutName, true, 0, 0, "fake", string.Empty, []);

        public CoverageMap GetCoverage(string cutName) => CoverageMap.Empty;
        public CoverageMap GetTestCoverage(string cutName, int testIndex) => CoverageMap.Empty;

        public void Dispose() => Disposed = true;
    }

    private sealed class FakeFactory(Func<IEngineSession> open) : IEngineSessionFactory
    {
        public int Opens;

        public IEngineSession Open()
        {
            Opens++;
            return open();
        }
    }

    private static (EngineGateway Gateway, FakeSession Session, FakeFactory Factory, OperationLog Log) New()
    {
        var session = new FakeSession();
        var factory = new FakeFactory(() => session);
        var log = new OperationLog();
        return (new EngineGateway(factory, log), session, factory, log);
    }

    // ---- happy path ---------------------------------------------------------------------

    [Fact]
    public async Task Describe_returns_the_engine_identity()
    {
        (EngineGateway gateway, _, _, _) = New();
        using (gateway)
        {
            EngineResult<EngineDescription> result = await gateway.DescribeAsync(CancellationToken.None);

            Assert.True(result.IsSuccess);
            Assert.Equal(EngineOutcome.Ok, result.Outcome);
            Assert.Equal("1.9", result.Value.AbiVersion);
            Assert.NotEqual(Guid.Empty, result.CorrelationId);
        }
    }

    [Fact]
    public async Task Profiles_and_backends_are_projected_from_the_engine()
    {
        (EngineGateway gateway, _, _, _) = New();
        using (gateway)
        {
            EngineResult<IReadOnlyList<CompilerProfileRef>> profiles =
                await gateway.GetProfilesAsync(CancellationToken.None);
            EngineResult<IReadOnlyList<ExecutionBackendRef>> backends =
                await gateway.GetBackendsAsync(CancellationToken.None);

            Assert.Equal(2, profiles.Value!.Count);
            Assert.Equal("standard-c", profiles.Value[0].Id);

            ExecutionBackendRef backend = Assert.Single(backends.Value!);
            Assert.True(backend.Available);
            Assert.True(backend.Capabilities.HasFlag(BackendCapability.Execute));
        }
    }

    [Fact]
    public async Task The_session_is_opened_once_and_reused()
    {
        (EngineGateway gateway, _, FakeFactory factory, _) = New();
        using (gateway)
        {
            await gateway.DescribeAsync(CancellationToken.None);
            await gateway.GetProfilesAsync(CancellationToken.None);
            await gateway.GetBackendsAsync(CancellationToken.None);

            Assert.Equal(1, factory.Opens);
        }
    }

    // ---- serialisation ------------------------------------------------------------------

    [Fact]
    public async Task Requests_are_serialised_onto_one_thread()
    {
        var session = new FakeSession();
        var log = new OperationLog();
        int concurrent = 0;
        int maxConcurrent = 0;
        var threads = new System.Collections.Concurrent.ConcurrentBag<int>();

        session.OnDescribe = () =>
        {
            int now = Interlocked.Increment(ref concurrent);
            maxConcurrent = Math.Max(maxConcurrent, now);
            threads.Add(Environment.CurrentManagedThreadId);
            Thread.Sleep(5);   // hold the engine long enough for overlap to be observable
            Interlocked.Decrement(ref concurrent);
        };

        using var gateway = new EngineGateway(new FakeFactory(() => session), log);

        await Task.WhenAll(Enumerable.Range(0, 12)
            .Select(_ => gateway.DescribeAsync(CancellationToken.None)));

        // The engine is not thread-safe: never two at once, and always the SAME thread.
        Assert.Equal(1, maxConcurrent);
        Assert.Single(threads.Distinct());
        Assert.Equal(12, session.DescribeCalls);
    }

    // ---- cancellation (honest: boundary only) -------------------------------------------

    [Fact]
    public async Task A_request_cancelled_before_it_starts_never_reaches_the_engine()
    {
        (EngineGateway gateway, FakeSession session, _, _) = New();
        using (gateway)
        {
            using var cts = new CancellationTokenSource();
            await cts.CancelAsync();

            EngineResult<EngineDescription> result = await gateway.DescribeAsync(cts.Token);

            Assert.Equal(EngineOutcome.Cancelled, result.Outcome);
            Assert.False(result.IsSuccess);
            Assert.Equal(0, session.DescribeCalls);   // nothing was executed
        }
    }

    // ---- failure classification ---------------------------------------------------------

    [Fact]
    public async Task A_missing_engine_library_reports_Unavailable_and_is_not_retried()
    {
        var factory = new FakeFactory(() =>
            throw new EngineUnavailableException("Engine.dll not found."));
        using var gateway = new EngineGateway(factory, new OperationLog());

        EngineResult<EngineDescription> first = await gateway.DescribeAsync(CancellationToken.None);
        EngineResult<EngineDescription> second = await gateway.DescribeAsync(CancellationToken.None);

        Assert.Equal(EngineOutcome.Unavailable, first.Outcome);
        Assert.Equal(EngineOutcome.Unavailable, second.Outcome);
        Assert.Contains("not found", first.Message);

        // A missing engine costs ONE failed attempt, not one per request.
        Assert.Equal(1, factory.Opens);
    }

    [Fact]
    public async Task An_incompatible_engine_reports_VersionMismatch()
    {
        var factory = new FakeFactory(() =>
            throw new EngineVersionMismatchException("Engine.dll reports ABI 2.0."));
        using var gateway = new EngineGateway(factory, new OperationLog());

        EngineResult<EngineDescription> result = await gateway.DescribeAsync(CancellationToken.None);

        Assert.Equal(EngineOutcome.VersionMismatch, result.Outcome);
        Assert.Contains("2.0", result.Message);
    }

    [Fact]
    public async Task A_failing_call_reports_Failed_and_leaves_the_session_usable()
    {
        var session = new FakeSession { OnDescribe = () => throw new InvalidOperationException("boom") };
        using var gateway = new EngineGateway(new FakeFactory(() => session), new OperationLog());

        EngineResult<EngineDescription> failed = await gateway.DescribeAsync(CancellationToken.None);
        session.OnDescribe = null;
        EngineResult<IReadOnlyList<CompilerProfileRef>> after =
            await gateway.GetProfilesAsync(CancellationToken.None);

        Assert.Equal(EngineOutcome.Failed, failed.Outcome);
        Assert.Equal("boom", failed.Message);
        Assert.True(after.IsSuccess);   // a failed CALL is not an unusable engine
    }

    // ---- tracing ------------------------------------------------------------------------

    [Fact]
    public async Task Every_request_is_traced_with_its_correlation_id_and_outcome()
    {
        (EngineGateway gateway, _, _, OperationLog log) = New();
        using (gateway)
        {
            EngineResult<EngineDescription> result = await gateway.DescribeAsync(CancellationToken.None);

            EngineOperationRecord record = Assert.Single(log.Recent);
            Assert.Equal("engine.describe", record.Operation);
            Assert.Equal(result.CorrelationId, record.CorrelationId);
            Assert.Equal(EngineOutcome.Ok, record.Outcome);
            Assert.Equal("1.9", record.AbiVersion);
        }
    }

    [Fact]
    public async Task Failures_are_traced_too()
    {
        var factory = new FakeFactory(() => throw new EngineUnavailableException("no engine"));
        var log = new OperationLog();
        using var gateway = new EngineGateway(factory, log);

        await gateway.GetBackendsAsync(CancellationToken.None);

        EngineOperationRecord record = Assert.Single(log.Recent);
        Assert.Equal("engine.backends", record.Operation);
        Assert.Equal(EngineOutcome.Unavailable, record.Outcome);
    }

    // ---- shutdown -----------------------------------------------------------------------

    [Fact]
    public async Task Disposing_closes_the_session_on_the_engine_thread()
    {
        (EngineGateway gateway, FakeSession session, _, _) = New();
        await gateway.DescribeAsync(CancellationToken.None);

        gateway.Dispose();

        Assert.True(session.Disposed);
    }

    [Fact]
    public async Task Requests_after_shutdown_report_Unavailable_rather_than_hanging()
    {
        (EngineGateway gateway, _, _, _) = New();
        await gateway.DescribeAsync(CancellationToken.None);
        gateway.Dispose();

        EngineResult<EngineDescription> result = await gateway.DescribeAsync(CancellationToken.None);

        Assert.Equal(EngineOutcome.Unavailable, result.Outcome);
    }

    [Fact]
    public void Disposing_twice_is_safe()
    {
        (EngineGateway gateway, _, _, _) = New();
        gateway.Dispose();
        gateway.Dispose();
    }
}
