using System.Diagnostics;
using CanDoIt.TestStudio.Core.Snapshot;
using CanDoIt.TestStudio.Services.Snapshot;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies snapshot production, capability gating, cancellation and scale.</summary>
public sealed class SnapshotSourceTests
{
    [Fact]
    public async Task Synthetic_source_builds_the_requested_shape()
    {
        var source = new SyntheticProjectSnapshotSource(
            environments: 2, unitsPerEnvironment: 3, functionsPerUnit: 4, testsPerFunction: 5);

        SnapshotResult result = await source.LoadAsync("p", null, CancellationToken.None);

        Assert.True(result.IsSuccess);
        ProjectSnapshot snapshot = result.Snapshot!;
        Assert.Equal(2, snapshot.Environments.Count);
        Assert.Equal(3, snapshot.Environments[0].Units.Count);
        Assert.Equal(4, snapshot.Environments[0].Units[0].Functions.Count);
        Assert.Equal(5, snapshot.Environments[0].Units[0].Functions[0].Tests.Count);
        Assert.Equal(6, snapshot.UnitCount);   // 2 environments * 3 units
    }

    [Fact]
    public async Task Synthetic_source_marks_first_unit_as_under_test_rest_stubbed()
    {
        var source = new SyntheticProjectSnapshotSource(1, 3, 1, 1);
        SnapshotResult result = await source.LoadAsync("p", null, CancellationToken.None);

        IReadOnlyList<UnitSnapshot> units = result.Snapshot!.Environments[0].Units;
        Assert.Equal(UnitRole.UnitUnderTest, units[0].Role);
        Assert.All(units.Skip(1), u => Assert.Equal(UnitRole.Stub, u.Role));
    }

    [Fact]
    public async Task Engine_source_reports_capability_unavailable_with_a_reason()
    {
        // Phase 0a exports do not exist, so the production source must gate, not fake.
        var source = new EngineProjectSnapshotSource(snapshotCapabilityAvailable: false);

        SnapshotResult result = await source.LoadAsync("real.cdiproj", null, CancellationToken.None);

        Assert.False(result.IsSuccess);
        Assert.Equal(SnapshotFailureKind.CapabilityUnavailable, result.Failure!.Kind);
        Assert.False(string.IsNullOrWhiteSpace(result.Failure.Message));
    }

    [Fact]
    public async Task Cancelled_load_returns_a_cancelled_failure_not_an_exception()
    {
        // A large synthetic project gives the cancellation a chance to be observed mid-build.
        var source = new SyntheticProjectSnapshotSource(50, 50, 50, 4);
        using var cts = new CancellationTokenSource();
        cts.Cancel();

        SnapshotResult result = await source.LoadAsync("p", null, cts.Token);

        Assert.False(result.IsSuccess);
        Assert.Equal(SnapshotFailureKind.Cancelled, result.Failure!.Kind);
    }

    [Fact]
    public async Task Router_serves_sample_synthetically_and_real_paths_from_the_engine()
    {
        var router = new SnapshotSourceRouter(
            new EngineProjectSnapshotSource(snapshotCapabilityAvailable: false),
            new SyntheticProjectSnapshotSource(1, 1, 1, 1));

        SnapshotResult sample = await router.LoadAsync(
            SnapshotSourceRouter.SamplePath, null, CancellationToken.None);
        SnapshotResult real = await router.LoadAsync("real.cdiproj", null, CancellationToken.None);

        Assert.True(sample.IsSuccess);                                   // synthetic
        Assert.Equal(SnapshotFailureKind.CapabilityUnavailable, real.Failure!.Kind);  // engine
    }

    [Fact]
    public async Task Large_project_builds_within_a_generous_budget()
    {
        // ~100k functions: 4 environments * 50 units * 500 functions, 2 tests each = 200k tests.
        // This is a build-throughput check, not a UI check - the tree is lazy (below).
        var source = new SyntheticProjectSnapshotSource(
            environments: 4, unitsPerEnvironment: 50, functionsPerUnit: 500, testsPerFunction: 2);

        var stopwatch = Stopwatch.StartNew();
        SnapshotResult result = await source.LoadAsync("big", null, CancellationToken.None);
        stopwatch.Stop();

        Assert.True(result.IsSuccess);
        Assert.Equal(200, result.Snapshot!.UnitCount);
        // Generous ceiling: the point is "does not hang", not a micro-benchmark.
        Assert.True(stopwatch.Elapsed < TimeSpan.FromSeconds(10),
            $"Synthetic build took {stopwatch.Elapsed}, expected < 10s.");
    }
}
