using CanDoIt.TestStudio.Core.Snapshot;

namespace CanDoIt.TestStudio.Services.Snapshot;

/// <summary>
/// Produces a snapshot in memory, with no engine.
/// </summary>
/// <remarks>
/// <para>
/// TWO HONEST PURPOSES. It backs the unit and stress tests, and it backs the labelled
/// "sample project" the user can open to see the Explorer work before the Phase 0a native
/// exports exist. It is NOT a stand-in for the engine and never pretends to be: the data is
/// clearly sample data, generated deterministically from a seed, and the class name says so.
/// </para>
/// <para>
/// Because it builds the same immutable <see cref="ProjectSnapshot"/> the engine source will,
/// it exercises the entire Explorer / Properties / selection stack for real - the only thing
/// synthetic is where the numbers come from. That is what lets Stage 7's "responsive with
/// 100k functions" requirement be tested today rather than after Phase 0a.
/// </para>
/// </remarks>
public sealed class SyntheticProjectSnapshotSource : IProjectSnapshotSource
{
    private readonly int _environments;
    private readonly int _unitsPerEnvironment;
    private readonly int _functionsPerUnit;
    private readonly int _testsPerFunction;

    /// <summary>Creates a source that generates a project of the requested shape.</summary>
    /// <remarks>
    /// The defaults describe a small, readable sample. The stress tests pass larger counts to
    /// reach the 100k-function scale without hand-authoring data.
    /// </remarks>
    public SyntheticProjectSnapshotSource(
        int environments = 2,
        int unitsPerEnvironment = 4,
        int functionsPerUnit = 6,
        int testsPerFunction = 4)
    {
        _environments = environments;
        _unitsPerEnvironment = unitsPerEnvironment;
        _functionsPerUnit = functionsPerUnit;
        _testsPerFunction = testsPerFunction;
    }

    /// <inheritdoc />
    public Task<SnapshotResult> LoadAsync(
        string projectPath,
        IProgress<SnapshotProgress>? progress,
        CancellationToken cancellationToken)
    {
        // Generation is CPU work; run it off the caller's thread so a large synthetic project
        // exercises the same async path the real engine load will (Commandment 12/13).
        //
        // The token is passed to Build, NOT to Task.Run: an already-cancelled token given to
        // Task.Run faults the task before Build runs, which would surface cancellation as an
        // exception. We want it as a Cancelled RESULT, so Build observes the token itself.
        return Task.Run(() => Build(projectPath, progress, cancellationToken), CancellationToken.None);
    }

    private SnapshotResult Build(
        string projectPath,
        IProgress<SnapshotProgress>? progress,
        CancellationToken cancellationToken)
    {
        try
        {
            var environments = new List<EnvironmentSnapshot>(_environments);

            for (int e = 0; e < _environments; e++)
            {
                cancellationToken.ThrowIfCancellationRequested();
                progress?.Report(new SnapshotProgress("Reading environments", e, _environments));

                var units = new List<UnitSnapshot>(_unitsPerEnvironment);
                for (int u = 0; u < _unitsPerEnvironment; u++)
                {
                    var functions = new List<FunctionSnapshot>(_functionsPerUnit);
                    for (int f = 0; f < _functionsPerUnit; f++)
                    {
                        var tests = new List<TestSnapshot>(_testsPerFunction);
                        for (int t = 0; t < _testsPerFunction; t++)
                        {
                            tests.Add(new TestSnapshot(
                                Id: (f * _testsPerFunction) + t,
                                Name: $"T_{f}_{t}",
                                Category: t % 2 == 0 ? "boundary" : "nominal",
                                LastResult: ResultFor(e, u, f, t)));
                        }

                        functions.Add(new FunctionSnapshot(
                            Name: $"Function_{u}_{f}",
                            Signature: $"int Function_{u}_{f}(int a, int b)",
                            Complexity: 1 + ((f * 3) % 12),
                            Tests: tests));
                    }

                    // The first unit in each environment is the code under test; the rest are
                    // stubbed dependencies, so the sample shows every role.
                    units.Add(new UnitSnapshot(
                        Name: $"module_{u}.c",
                        Path: $"src/module_{u}.c",
                        Role: u == 0 ? UnitRole.UnitUnderTest : UnitRole.Stub,
                        Functions: functions));
                }

                environments.Add(new EnvironmentSnapshot(
                    Name: $"Environment_{e}",
                    Toolchain: "host-msvc",
                    Units: units));
            }

            string name = Path.GetFileNameWithoutExtension(projectPath);
            var snapshot = new ProjectSnapshot(
                Name: string.IsNullOrEmpty(name) ? "Sample Project" : name,
                Path: projectPath,
                Environments: environments);

            return SnapshotResult.Success(snapshot);
        }
        catch (OperationCanceledException)
        {
            return SnapshotResult.Fail(SnapshotFailureKind.Cancelled, "The load was cancelled.");
        }
    }

    /// <summary>A deterministic spread of results so the sample shows every status glyph.</summary>
    private static TestResult ResultFor(int e, int u, int f, int t)
    {
        int hash = (((e * 31) + u) * 31 + f) * 31 + t;
        return (hash % 7) switch
        {
            0 => TestResult.Failed,
            1 => TestResult.Error,
            2 => TestResult.Skipped,
            3 => TestResult.Unknown,
            _ => TestResult.Passed
        };
    }
}
