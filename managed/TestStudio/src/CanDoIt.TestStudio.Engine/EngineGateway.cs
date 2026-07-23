using System.Collections.Concurrent;
using System.Diagnostics;
using CanDoIt.TestStudio.Core.Engine;

namespace CanDoIt.TestStudio.Engine;

/// <summary>
/// The application's engine gateway: one engine, one thread, serialised requests, every
/// crossing traced.
/// </summary>
/// <remarks>
/// <para>
/// WHY A DEDICATED THREAD rather than a lock or the thread pool. The engine is not thread-safe,
/// and native handles are safest used from the thread that created them. A single long-lived
/// worker gives both properties by construction: there is exactly one thread that ever touches
/// the engine, so no future caller can accidentally introduce concurrency.
/// </para>
/// <para>
/// CANCELLATION IS OBSERVED AT BOUNDARIES ONLY, because the current engine contract is
/// synchronous and offers no interruption. A token is checked when a request is submitted and
/// again when it is dequeued; a request already executing runs to completion. This is stated
/// rather than hidden so the UI does not offer a cancel it cannot honour (Commandment 9). When
/// the engine gains interruption, only this class changes.
/// </para>
/// <para>
/// THE SESSION IS OPENED LAZILY AND AT MOST ONCE. If the engine is unavailable the reason is
/// remembered and returned immediately thereafter, so a missing engine costs one failed attempt
/// rather than one per request.
/// </para>
/// </remarks>
public sealed class EngineGateway : IEngineGateway, IDisposable
{
    private readonly IEngineSessionFactory _factory;
    private readonly IOperationLog _log;
    private readonly BlockingCollection<Action> _queue = new(new ConcurrentQueue<Action>());
    private readonly Thread _thread;

    /// <summary>The live session, or null until first use / after a failed open.</summary>
    private IEngineSession? _session;

    /// <summary>Set once the engine has been found unusable, with the outcome to report.</summary>
    private (EngineOutcome Outcome, string Message)? _unusable;

    private bool _disposed;

    /// <summary>Creates the gateway. The engine is not touched until the first request.</summary>
    public EngineGateway(IEngineSessionFactory factory, IOperationLog log)
    {
        _factory = factory ?? throw new ArgumentNullException(nameof(factory));
        _log = log ?? throw new ArgumentNullException(nameof(log));

        _thread = new Thread(Run)
        {
            IsBackground = true,   // never keeps the process alive
            Name = "CanDoIt Engine",
        };
        _thread.Start();
    }

    /// <inheritdoc />
    public Task<EngineResult<EngineDescription>> DescribeAsync(CancellationToken cancellationToken) =>
        ExecuteAsync("engine.describe", string.Empty, session => session.Describe(), cancellationToken);

    /// <inheritdoc />
    public Task<EngineResult<IReadOnlyList<CompilerProfileRef>>> GetProfilesAsync(
        CancellationToken cancellationToken) =>
        ExecuteAsync("engine.profiles", string.Empty, session => session.GetProfiles(), cancellationToken);

    /// <inheritdoc />
    public Task<EngineResult<IReadOnlyList<ExecutionBackendRef>>> GetBackendsAsync(
        CancellationToken cancellationToken) =>
        ExecuteAsync("engine.backends", string.Empty, session => session.GetBackends(), cancellationToken);

    /// <inheritdoc />
    public Task<EngineResult<Core.Abi.AnalysisReport>> AnalyzeAsync(
        AnalysisRequest request, CancellationToken cancellationToken)
    {
        ArgumentNullException.ThrowIfNull(request);

        return ExecuteAsync(
            "project.analyze",
            $"sources={request.SourceFiles.Count} includes={request.IncludeDirs.Count}",
            session => session.Analyze(request),
            cancellationToken);
    }

    /// <summary>
    /// The one path every engine request takes: queue, execute on the engine thread, time it,
    /// classify the outcome, trace it, and return a result.
    /// </summary>
    /// <remarks>
    /// Every future operation goes through here. That is the point: timing, correlation,
    /// tracing and failure classification are decided once, so no operation can invent its own.
    /// </remarks>
    public Task<EngineResult<TestGenerationResult>> GenerateTestsAsync(
        GenerateTestsRequest request, CancellationToken cancellationToken)
    {
        ArgumentNullException.ThrowIfNull(request);

        return ExecuteAsync(
            "tests.generate",
            $"cut={request.CutName} includes={request.IncludeDirs.Count}",
            session => session.GenerateTests(request),
            cancellationToken);
    }

    public Task<EngineResult<TestRunResult>> RunTestsAsync(
        RunTestsRequest request, CancellationToken cancellationToken)
    {
        ArgumentNullException.ThrowIfNull(request);

        return ExecuteAsync(
            "tests.run",
            $"cut={request.CutName} backend={request.BackendId ?? "(any)"}",
            session => session.RunTests(request),
            cancellationToken);
    }

    public Task<EngineResult<BaselineResult>> RecordBaselineAsync(
        RecordBaselineRequest request, CancellationToken cancellationToken)
    {
        ArgumentNullException.ThrowIfNull(request);

        return ExecuteAsync(
            "tests.baseline",
            $"cut={request.CutName}",
            session => session.RecordBaseline(request),
            cancellationToken);
    }

    public Task<EngineResult<CoverageMap>> GetCoverageAsync(
        string cutName, CancellationToken cancellationToken)
    {
        ArgumentException.ThrowIfNullOrEmpty(cutName);

        return ExecuteAsync(
            "coverage.map",
            $"cut={cutName}",
            session => session.GetCoverage(cutName),
            cancellationToken);
    }

    public Task<EngineResult<CoverageMap>> GetTestCoverageAsync(
        string cutName, int testIndex, CancellationToken cancellationToken)
    {
        ArgumentException.ThrowIfNullOrEmpty(cutName);

        return ExecuteAsync(
            "coverage.test",
            $"cut={cutName} test={testIndex}",
            session => session.GetTestCoverage(cutName, testIndex),
            cancellationToken);
    }

    private Task<EngineResult<T>> ExecuteAsync<T>(
        string operation,
        string parameters,
        Func<IEngineSession, T> work,
        CancellationToken cancellationToken)
    {
        Guid correlationId = Guid.NewGuid();

        if (_disposed)
        {
            return Task.FromResult(Complete<T>(
                operation, parameters, correlationId, TimeSpan.Zero,
                EngineOutcome.Unavailable, "The engine gateway has been shut down."));
        }

        // Boundary cancellation #1: the caller gave up before we queued anything.
        if (cancellationToken.IsCancellationRequested)
        {
            return Task.FromResult(Complete<T>(
                operation, parameters, correlationId, TimeSpan.Zero,
                EngineOutcome.Cancelled, "Cancelled before the request started."));
        }

        var completion = new TaskCompletionSource<EngineResult<T>>(
            TaskCreationOptions.RunContinuationsAsynchronously);

        try
        {
            _queue.Add(() => completion.SetResult(
                RunOnEngineThread(operation, parameters, correlationId, work, cancellationToken)));
        }
        catch (InvalidOperationException)
        {
            // The queue was completed by Dispose between the check above and here.
            return Task.FromResult(Complete<T>(
                operation, parameters, correlationId, TimeSpan.Zero,
                EngineOutcome.Unavailable, "The engine gateway has been shut down."));
        }

        return completion.Task;
    }

    /// <summary>Executes one request. Runs ONLY on the engine thread.</summary>
    private EngineResult<T> RunOnEngineThread<T>(
        string operation,
        string parameters,
        Guid correlationId,
        Func<IEngineSession, T> work,
        CancellationToken cancellationToken)
    {
        // Boundary cancellation #2: the caller gave up while this sat in the queue. Once the
        // engine call below begins it cannot be interrupted.
        if (cancellationToken.IsCancellationRequested)
        {
            return Complete<T>(operation, parameters, correlationId, TimeSpan.Zero,
                EngineOutcome.Cancelled, "Cancelled before the request started.");
        }

        var clock = Stopwatch.StartNew();

        if (!TryEnsureSession(out IEngineSession? session, out EngineOutcome outcome, out string message))
        {
            clock.Stop();
            return Complete<T>(operation, parameters, correlationId, clock.Elapsed, outcome, message);
        }

        try
        {
            T value = work(session!);
            clock.Stop();
            return Complete(operation, parameters, correlationId, clock.Elapsed, value);
        }
        catch (Exception ex)
        {
            // A failed CALL, not an unusable engine: the session stays open for the next request.
            clock.Stop();
            return Complete<T>(operation, parameters, correlationId, clock.Elapsed,
                EngineOutcome.Failed, ex.Message);
        }
    }

    /// <summary>Opens the session on first use; remembers a permanent failure.</summary>
    private bool TryEnsureSession(out IEngineSession? session, out EngineOutcome outcome, out string message)
    {
        if (_unusable is { } known)
        {
            session = null;
            (outcome, message) = known;
            return false;
        }

        if (_session is not null)
        {
            session = _session;
            outcome = EngineOutcome.Ok;
            message = string.Empty;
            return true;
        }

        try
        {
            _session = _factory.Open();
            session = _session;
            outcome = EngineOutcome.Ok;
            message = string.Empty;
            return true;
        }
        catch (EngineVersionMismatchException ex)
        {
            _unusable = (EngineOutcome.VersionMismatch, ex.Message);
        }
        catch (EngineUnavailableException ex)
        {
            _unusable = (EngineOutcome.Unavailable, ex.Message);
        }
        catch (Exception ex)
        {
            _unusable = (EngineOutcome.Unavailable, ex.Message);
        }

        session = null;
        (outcome, message) = _unusable!.Value;
        return false;
    }

    /// <summary>Records a successful operation and builds its result.</summary>
    private EngineResult<T> Complete<T>(
        string operation, string parameters, Guid correlationId, TimeSpan duration, T value)
    {
        Trace(operation, parameters, correlationId, duration, EngineOutcome.Ok, string.Empty);
        return EngineResult<T>.Ok(value, correlationId, duration);
    }

    /// <summary>Records a failed operation and builds its result.</summary>
    private EngineResult<T> Complete<T>(
        string operation, string parameters, Guid correlationId, TimeSpan duration,
        EngineOutcome outcome, string message)
    {
        Trace(operation, parameters, correlationId, duration, outcome, message);
        return EngineResult<T>.Failure(outcome, message, correlationId, duration);
    }

    private void Trace(
        string operation, string parameters, Guid correlationId, TimeSpan duration,
        EngineOutcome outcome, string message) =>
        _log.Record(new EngineOperationRecord(
            DateTimeOffset.Now, correlationId, operation, parameters, duration, outcome, message,
            _session?.AbiVersion ?? string.Empty));

    /// <summary>The engine thread: one request at a time, forever, until shutdown.</summary>
    private void Run()
    {
        try
        {
            foreach (Action request in _queue.GetConsumingEnumerable())
            {
                // A request never throws out of here: RunOnEngineThread converts every failure
                // into a result. Guarding anyway means a defect cannot kill the thread and strand
                // every later request in a task that never completes.
                try
                {
                    request();
                }
                catch
                {
                }
            }
        }
        catch (ObjectDisposedException)
        {
            // Dispose stopped waiting and tore down the queue while this thread was still parked
            // in GetConsumingEnumerable. The inner guard cannot catch this - it comes from the
            // enumerator itself, not from a request - and on this thread there is no caller to
            // receive it, so it would go unhandled and take the process down.
            //
            // Shutdown is already underway and the queue is gone, so there is nothing to drain
            // and nothing worth reporting. Fall through and dispose the session as usual.
        }

        _session?.Dispose();
        _session = null;
    }

    /// <inheritdoc />
    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }

        _disposed = true;

        // Stop accepting work, then let the thread drain and dispose the session on the same
        // thread that created it - the only thread allowed to touch the engine.
        _queue.CompleteAdding();

        // Dispose the queue only once the thread has actually left it. Tearing it down under a
        // parked consumer is the primary cause of the crash the catch in Run() guards against;
        // this removes the cause rather than relying on the guard.
        //
        // The timeout is not a safety margin - an engine call (compile, run, analyse) can outlast
        // five seconds in normal use, so this path is reached in ordinary operation, not only when
        // something is wedged. Leaking a BlockingCollection on the way out of the process is a
        // trivial cost; crashing on exit is not.
        if (_thread.Join(TimeSpan.FromSeconds(5)))
        {
            _queue.Dispose();
        }
    }
}
