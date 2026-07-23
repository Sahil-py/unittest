using CanDoIt.TestStudio.Core.Engine;

namespace CanDoIt.TestStudio.Engine;

/// <summary>
/// One live connection to the native engine, used only from the gateway's engine thread.
/// </summary>
/// <remarks>
/// <para>
/// The seam between the gateway's POLICY (threading, serialisation, tracing, result shape) and
/// the interop CALL. It exists for one concrete reason: the gateway must be provable without a
/// native engine on the machine. Tests substitute a session that blocks, throws, or reports a
/// version mismatch, and every path through the pipeline becomes reachable.
/// </para>
/// <para>
/// Implementations are NOT thread-safe and are not required to be: the gateway guarantees a
/// single thread ever touches one.
/// </para>
/// </remarks>
public interface IEngineSession : IDisposable
{
    /// <summary>The ABI contract in force, e.g. <c>1.9</c>.</summary>
    string AbiVersion { get; }

    /// <summary>Engine identity and readiness.</summary>
    EngineDescription Describe();

    /// <summary>The compiler profiles the engine knows about.</summary>
    IReadOnlyList<CompilerProfileRef> GetProfiles();

    /// <summary>The execution backends the engine exposes.</summary>
    IReadOnlyList<ExecutionBackendRef> GetBackends();

    /// <summary>Parses and analyses the request's sources, returning the engine's function model.</summary>
    Core.Abi.AnalysisReport Analyze(AnalysisRequest request);

    /// <summary>Generate tests for one function. Called ONLY on the gateway's engine thread.</summary>
    TestGenerationResult GenerateTests(GenerateTestsRequest request);

    /// <summary>Run a function's generated tests. Called ONLY on the gateway's engine thread.</summary>
    TestRunResult RunTests(RunTestsRequest request);

    /// <summary>Record a baseline for a function's generated tests. Engine thread only.</summary>
    BaselineResult RecordBaseline(RecordBaselineRequest request);

    /// <summary>The per-line coverage map for a function. Projects the last run; runs nothing.</summary>
    CoverageMap GetCoverage(string cutName);

    /// <summary>The per-line coverage of ONE test case - the lines that single test executed.</summary>
    CoverageMap GetTestCoverage(string cutName, int testIndex);
}

/// <summary>Opens engine sessions. One per gateway, invoked on the engine thread.</summary>
public interface IEngineSessionFactory
{
    /// <summary>
    /// Opens a session, performing the version handshake.
    /// </summary>
    /// <exception cref="EngineUnavailableException">The native library could not be loaded.</exception>
    /// <exception cref="EngineVersionMismatchException">The engine speaks an unusable contract.</exception>
    IEngineSession Open();
}

/// <summary>The native engine could not be reached at all.</summary>
/// <remarks>
/// Distinct from a failed call: nothing was executed, and the application is expected to keep
/// running with engine features unavailable rather than treating this as a fault.
/// </remarks>
public sealed class EngineUnavailableException(string message, Exception? inner = null)
    : Exception(message, inner);

/// <summary>The engine is present but its ABI is not usable by this build.</summary>
public sealed class EngineVersionMismatchException(string message, Exception? inner = null)
    : Exception(message, inner);
