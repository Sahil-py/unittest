using CanDoIt.TestStudio.Core;
using CanDoIt.TestStudio.Core.Engine;

namespace CanDoIt.TestStudio.ViewModels;

/// <summary>
/// Generate, run and record-baseline for one function - the engine operations, without a pane.
/// </summary>
/// <remarks>
/// <para>
/// This logic used to live in the Test Explorer pane. That pane was a second tree showing the same
/// tests as the Project Explorer, so it was removed; the OPERATIONS it hosted are not UI and belong
/// here, where the coordinator can drive them and the results flow to the one tree that remains.
/// </para>
/// <para>
/// The single side effect is <see cref="GeneratedTestStore.Set"/>: generation, run and baseline all
/// write the refreshed cases there, and every surface (Project Explorer, Test Case Editor) reads
/// from it. Verdicts are REPLACED wholesale, never patched - the engine returns the complete current
/// set each time, so a partial update could only resurrect a case the engine no longer reports.
/// </para>
/// <para>
/// A run's headline goes to <see cref="IStatusService"/> rather than a private label, so the result
/// is visible wherever the user is looking instead of only inside a pane they must first find.
/// </para>
/// </remarks>
public sealed class TestOperations
{
    private readonly IEngineGateway _gateway;
    private readonly GeneratedTestStore _store;
    private readonly IStatusService _status;

    /// <summary>Creates the operations service over the engine seam and the shared store.</summary>
    public TestOperations(IEngineGateway gateway, GeneratedTestStore store, IStatusService status)
    {
        _gateway = gateway ?? throw new ArgumentNullException(nameof(gateway));
        _store = store ?? throw new ArgumentNullException(nameof(store));
        _status = status ?? throw new ArgumentNullException(nameof(status));
    }

    /// <summary>Generates tests for one function and publishes them to the store.</summary>
    /// <remarks>
    /// The declared <paramref name="toolchain"/> is passed through so the engine builds the harness
    /// with the configured compiler, defines and flags - and captures that configuration onto the
    /// generated tests, so a later run needs no re-configuration.
    /// </remarks>
    public async Task GenerateAsync(
        string unitPath, string cutName, ToolchainConfiguration toolchain,
        CancellationToken cancellationToken = default)
    {
        EngineResult<TestGenerationResult> result = await _gateway
            .GenerateTestsAsync(
                new GenerateTestsRequest(unitPath, cutName, toolchain.IncludeDirs, toolchain),
                cancellationToken)
            .ConfigureAwait(false);

        if (!result.IsSuccess || result.Value is null)
        {
            // A function that could not be generated for is NOT the same as one that yielded no
            // tests. Saying which prevents a typo from looking like a degenerate function.
            _status.Set(string.IsNullOrWhiteSpace(result.Message)
                ? $"Could not generate tests for {cutName}."
                : result.Message);
            return;
        }

        TestGenerationResult generated = result.Value;
        _store.Set(generated.CutName, generated.Tests);
        _status.Set(generated.Tests.Count == 0
            ? $"{cutName}: no testable inputs - nothing to generate."
            : $"{cutName}: generated {generated.Tests.Count} test(s).");
    }

    /// <summary>Runs a function's generated tests and writes the verdicts back to the store.</summary>
    public async Task RunForAsync(string cutName, CancellationToken cancellationToken = default)
    {
        EngineResult<TestRunResult> result = await _gateway
            .RunTestsAsync(new RunTestsRequest(cutName), cancellationToken)
            .ConfigureAwait(false);

        if (!result.IsSuccess || result.Value is null)
        {
            _status.Set(string.IsNullOrWhiteSpace(result.Message)
                ? $"Could not run tests for {cutName}."
                : result.Message);
            return;
        }

        TestRunResult run = result.Value;
        // Verdicts were written back into the engine's cases; publish the refreshed set.
        _store.Set(run.CutName, run.Tests);
        _status.Set(run.Headline);
    }

    /// <summary>
    /// Records the current behaviour as the expected baseline. EXPLICIT by design - never automatic,
    /// and never described as verifying correctness.
    /// </summary>
    public async Task RecordBaselineForAsync(string cutName, CancellationToken cancellationToken = default)
    {
        EngineResult<BaselineResult> result = await _gateway
            .RecordBaselineAsync(new RecordBaselineRequest(cutName), cancellationToken)
            .ConfigureAwait(false);

        if (!result.IsSuccess || result.Value is null)
        {
            _status.Set(string.IsNullOrWhiteSpace(result.Message)
                ? $"Could not record a baseline for {cutName}."
                : result.Message);
            return;
        }

        BaselineResult baseline = result.Value;
        _store.Set(baseline.CutName, baseline.Tests);
        _status.Set(baseline.Headline);
    }
}
