using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Engine;

using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.ViewModels;
using CanDoIt.TestStudio.ViewModels.Panes;

namespace CanDoIt.TestStudio.Tests;

/// <summary>A gateway that must never be called. Used where a coordinator is required but unused.</summary>
internal sealed class UnusedGenerationGateway : IEngineGateway
{
    public Task<EngineResult<EngineDescription>> DescribeAsync(CancellationToken ct) =>
        throw new NotSupportedException();
    public Task<EngineResult<IReadOnlyList<CompilerProfileRef>>> GetProfilesAsync(CancellationToken ct) =>
        throw new NotSupportedException();
    public Task<EngineResult<IReadOnlyList<ExecutionBackendRef>>> GetBackendsAsync(CancellationToken ct) =>
        throw new NotSupportedException();
    public Task<EngineResult<AnalysisReport>> AnalyzeAsync(AnalysisRequest r, CancellationToken ct) =>
        throw new NotSupportedException();
    public Task<EngineResult<TestGenerationResult>> GenerateTestsAsync(GenerateTestsRequest r, CancellationToken ct) =>
        throw new NotSupportedException();
    public Task<EngineResult<TestRunResult>> RunTestsAsync(RunTestsRequest r, CancellationToken ct) =>
        throw new NotSupportedException();
    public Task<EngineResult<BaselineResult>> RecordBaselineAsync(RecordBaselineRequest r, CancellationToken ct) =>
        throw new NotSupportedException();
    public Task<EngineResult<CoverageMap>> GetCoverageAsync(string cutName, CancellationToken ct) =>
        throw new NotSupportedException();
    public Task<EngineResult<CoverageMap>> GetTestCoverageAsync(string cutName, int testIndex, CancellationToken ct) =>
        throw new NotSupportedException();
}

/// <summary>An ABI provider with nothing analysed, so scope resolution finds no targets.</summary>
internal sealed class EmptyAbiProvider : IAbiProvider
{
    public IAbiSnapshot Current { get; } = new AbiSnapshot([]);

    public event EventHandler? Changed
    {
        add { }
        remove { }
    }

    public void Dispose() { }
}

/// <summary>Shared factory so every command-wiring test builds the coordinator the same way.</summary>
/// <summary>A toolchain dialog that records that it was asked to open, without a window.</summary>
internal sealed class FakeToolchainConfigDialog : IToolchainConfigDialog
{
    public int ShowCount { get; private set; }
    public bool Show() { ShowCount++; return false; }
}

/// <summary>An in-memory toolchain service for tests - never persists, holds whatever it is given.</summary>
internal sealed class FakeToolchainService : IToolchainService
{
    public ToolchainConfiguration Current { get; private set; } = ToolchainConfiguration.None;
    public void Set(ToolchainConfiguration configuration)
    {
        Current = configuration ?? ToolchainConfiguration.None;
        Changed?.Invoke(this, EventArgs.Empty);
    }
    public event EventHandler? Changed;
}

internal static class GenerationDoubles
{
    public static TestGenerationCoordinator NewCoordinator() =>
        new(new EmptyAbiProvider(),
            new FakeWorkspaceService(),
            new TestOperations(
                new UnusedGenerationGateway(), new GeneratedTestStore(), new StatusService()),
            new FakeToolchainService());
}
