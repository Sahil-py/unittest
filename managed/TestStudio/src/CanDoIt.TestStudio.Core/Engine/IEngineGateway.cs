namespace CanDoIt.TestStudio.Core.Engine;

/// <summary>Identity and readiness of the native engine backing this session.</summary>
/// <param name="Ready">Whether the engine reports itself initialised.</param>
/// <param name="AbiVersion">The contract in force, e.g. <c>1.9</c>.</param>
/// <param name="EngineVersion">The engine's own version string.</param>
/// <param name="BuildConfig">Its build configuration - a debug engine under a release UI is a defect.</param>
/// <param name="ProfileCount">How many compiler profiles it knows.</param>
/// <param name="BackendCount">How many execution backends it exposes.</param>
public readonly record struct EngineDescription(
    bool Ready,
    string AbiVersion,
    string EngineVersion,
    string BuildConfig,
    int ProfileCount,
    int BackendCount);

/// <summary>
/// A compiler profile the ENGINE owns, referenced by the application.
/// </summary>
/// <remarks>
/// Identity and label only. The managed application must never hold compiler knowledge -
/// standards, macros, layout rules and capabilities all live behind the engine's profile
/// manager, which is the only component permitted to read the profile knowledge base. A project
/// stores this <see cref="Id"/> and nothing more.
/// </remarks>
public readonly record struct CompilerProfileRef(string Id, string Name);

/// <summary>
/// What an execution backend can do. Mirrors the ABI's <c>CDI_CAP_*</c> flags exactly.
/// </summary>
/// <remarks>
/// The values match the native bitmask deliberately: this is a projection of an ABI-defined set,
/// not an independent vocabulary. Adding a member here without a corresponding native flag would
/// let the UI offer something the engine cannot do (Commandment 9).
/// </remarks>
[Flags]
public enum BackendCapability
{
    None = 0,
    Build = 0x1,
    Execute = 0x2,
    Oracle = 0x4,
    Coverage = 0x8,
}

/// <summary>An execution backend the engine can run tests through.</summary>
/// <param name="Id">Stable identifier, e.g. <c>host-msvc</c>.</param>
/// <param name="Name">Display name.</param>
/// <param name="Version">Toolchain version as the engine reports it.</param>
/// <param name="Available">Whether it is usable on this machine right now.</param>
/// <param name="Capabilities">What it supports. Never show a capability absent here (Commandment 9).</param>
public readonly record struct ExecutionBackendRef(
    string Id,
    string Name,
    string Version,
    bool Available,
    BackendCapability Capabilities);

/// <summary>
/// What to analyse: the sources, and where their headers live.
/// </summary>
/// <remarks>
/// The parameters of ONE gateway call - not a project model. Nothing here is persisted; the
/// caller assembles it from whatever it already knows (today, the open workspace).
/// </remarks>
/// <param name="Name">A label for the analysis, used only for engine-side identification.</param>
/// <param name="SourceFiles">Translation units to parse. Must not be empty.</param>
/// <param name="IncludeDirs">Header search directories used to resolve <c>#include</c>.</param>
public sealed record AnalysisRequest(
    string Name,
    IReadOnlyList<string> SourceFiles,
    IReadOnlyList<string> IncludeDirs);

/// <summary>
/// The application's only route to the native engine.
/// </summary>
/// <remarks>
/// <para>
/// ONE ENGINE, ONE THREAD, SERIALISED REQUESTS. The engine is not thread-safe, so the gateway
/// owns its execution: requests queue and run one at a time on a thread the gateway controls.
/// Concurrent engine access is not offered by this contract and must never be added to it.
/// </para>
/// <para>
/// CANCELLATION IS HONEST. Every method accepts a token, but the current engine contract is
/// synchronous and cannot be interrupted: a token is observed BEFORE a request starts, never
/// during it. Callers must therefore not present a cancel affordance for a request already
/// running. When the engine gains interruption support, this contract does not change - only
/// the implementation does.
/// </para>
/// <para>
/// FAILURE IS A VALUE. A missing engine library, an incompatible ABI or a rejected call all
/// return an <see cref="EngineResult{T}"/>, never an exception. The application must start and
/// run with no engine present.
/// </para>
/// </remarks>
public interface IEngineGateway
{
    /// <summary>Identity and readiness of the engine.</summary>
    Task<EngineResult<EngineDescription>> DescribeAsync(CancellationToken cancellationToken);

    /// <summary>The compiler profiles the engine knows about.</summary>
    Task<EngineResult<IReadOnlyList<CompilerProfileRef>>> GetProfilesAsync(CancellationToken cancellationToken);

    /// <summary>The execution backends the engine exposes, with availability and capabilities.</summary>
    Task<EngineResult<IReadOnlyList<ExecutionBackendRef>>> GetBackendsAsync(CancellationToken cancellationToken);

    /// <summary>
    /// Parses and analyses the given sources, returning the engine's function model.
    /// </summary>
    /// <remarks>
    /// Returns the code model together with the engine's diagnostic counts, so a caller can tell
    /// a clean analysis from one that completed with warnings or errors - a distinction the engine
    /// previously discarded.
    /// Like every gateway call it is serialised and cannot be interrupted once started.
    /// </remarks>
    Task<EngineResult<Abi.AnalysisReport>> AnalyzeAsync(
        AnalysisRequest request, CancellationToken cancellationToken);

    /// <summary>
    /// Generate test cases for ONE function-under-test and return them. Nothing is executed.
    /// </summary>
    /// <remarks>
    /// Goes through the gateway like every other engine call: the engine is single-threaded and
    /// the gateway is the seam that keeps it that way. A caller must never reach the engine
    /// directly, however convenient the shortcut looks from a view model.
    /// </remarks>
    Task<EngineResult<TestGenerationResult>> GenerateTestsAsync(
        GenerateTestsRequest request, CancellationToken cancellationToken);

    /// <summary>
    /// Compile and run the tests already generated for a function, returning the summary and the
    /// refreshed cases (running writes each verdict back into the model).
    /// </summary>
    Task<EngineResult<TestRunResult>> RunTestsAsync(
        RunTestsRequest request, CancellationToken cancellationToken);

    /// <summary>
    /// Record the CURRENT behaviour of a function's tests as their expected baseline.
    /// </summary>
    /// <remarks>
    /// Never call this implicitly. Recording declares "what this code does now is what it SHOULD
    /// do" - a judgement about code believed correct. Recorded against a defective unit, the
    /// defect becomes the reference and every later run agrees with it. A baseline detects
    /// CHANGE, not correctness.
    /// </remarks>
    Task<EngineResult<BaselineResult>> RecordBaselineAsync(
        RecordBaselineRequest request, CancellationToken cancellationToken);

    /// <summary>
    /// The per-line coverage map for a function - the data a source overlay colours.
    /// </summary>
    /// <remarks>
    /// Reflects the engine's CURRENT knowledge: after a run on a coverage-instrumented harness, lines
    /// carry real covered/partial/uncovered states; before that (or when the function was not
    /// instrumented) the map is empty. Reading it never runs anything - it projects what the last
    /// generation + run already measured.
    /// </remarks>
    Task<EngineResult<CoverageMap>> GetCoverageAsync(string cutName, CancellationToken cancellationToken);

    /// <summary>
    /// The per-line coverage of ONE test case - the lines that single test executed (its path).
    /// </summary>
    /// <remarks>
    /// <paramref name="testIndex"/> is the position of the test among the function's generated tests.
    /// A line the whole suite covers but this test does not reads as uncovered here - which is what
    /// makes per-test coverage show a single test's reach rather than the union.
    /// </remarks>
    Task<EngineResult<CoverageMap>> GetTestCoverageAsync(
        string cutName, int testIndex, CancellationToken cancellationToken);
}
