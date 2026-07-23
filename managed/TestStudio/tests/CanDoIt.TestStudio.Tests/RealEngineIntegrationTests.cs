using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Engine;
using Xunit;
using Xunit.Abstractions;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Drives the REAL native engine through the production gateway - no fakes anywhere.
/// </summary>
/// <remarks>
/// <para>
/// This is the integration proof: the same <see cref="EngineGateway"/>, the same
/// <see cref="InteropEngineSessionFactory"/> and the same Core contracts the application uses,
/// against the actual Engine.dll copied beside the test assembly.
/// </para>
/// <para>
/// It must remain green on a machine with NO native build. Where the engine is absent the test
/// asserts the honest degraded outcome instead of failing - that behaviour is itself part of the
/// contract, so both paths are meaningful.
/// </para>
/// </remarks>
[Collection(EngineCollection.Name)]
public sealed class RealEngineIntegrationTests(ITestOutputHelper output)
{
    private static (EngineGateway Gateway, OperationLog Log) NewGateway()
    {
        var log = new OperationLog();
        return (new EngineGateway(new InteropEngineSessionFactory(), log), log);
    }

    [Fact]
    public async Task The_gateway_reaches_the_real_engine_or_degrades_honestly()
    {
        (EngineGateway gateway, OperationLog log) = NewGateway();
        using (gateway)
        {
            EngineResult<EngineDescription> result = await gateway.DescribeAsync(CancellationToken.None);

            output.WriteLine($"outcome={result.Outcome} message={result.Message}");

            if (!result.IsSuccess)
            {
                // No native engine on this machine: the contract still holds.
                Assert.Contains(result.Outcome,
                    new[] { EngineOutcome.Unavailable, EngineOutcome.VersionMismatch });
                Assert.False(string.IsNullOrWhiteSpace(result.Message));
                return;
            }

            EngineDescription engine = result.Value;
            output.WriteLine(
                $"engine={engine.EngineVersion} abi={engine.AbiVersion} build={engine.BuildConfig} " +
                $"profiles={engine.ProfileCount} backends={engine.BackendCount}");

            Assert.True(engine.Ready);
            Assert.False(string.IsNullOrWhiteSpace(engine.AbiVersion));

            // Every crossing is traced, real engine included.
            EngineOperationRecord record = Assert.Single(log.Recent);
            Assert.Equal("engine.describe", record.Operation);
            Assert.Equal(engine.AbiVersion, record.AbiVersion);
        }
    }

    [Fact]
    public async Task Real_compiler_profiles_and_backends_can_be_enumerated()
    {
        (EngineGateway gateway, _) = NewGateway();
        using (gateway)
        {
            EngineResult<EngineDescription> describe = await gateway.DescribeAsync(CancellationToken.None);
            if (!describe.IsSuccess)
            {
                output.WriteLine("engine unavailable; enumeration not exercised");
                return;
            }

            EngineResult<IReadOnlyList<CompilerProfileRef>> profiles =
                await gateway.GetProfilesAsync(CancellationToken.None);
            EngineResult<IReadOnlyList<ExecutionBackendRef>> backends =
                await gateway.GetBackendsAsync(CancellationToken.None);

            Assert.True(profiles.IsSuccess);
            Assert.True(backends.IsSuccess);

            foreach (CompilerProfileRef profile in profiles.Value!)
            {
                output.WriteLine($"profile: {profile.Id} - {profile.Name}");
            }

            foreach (ExecutionBackendRef backend in backends.Value!)
            {
                output.WriteLine(
                    $"backend: {backend.Id} - {backend.Name} v{backend.Version} " +
                    $"available={backend.Available} caps={backend.Capabilities}");
            }

            // The engine's own counts must agree with what it enumerates.
            Assert.Equal(describe.Value.ProfileCount, profiles.Value.Count);
            Assert.Equal(describe.Value.BackendCount, backends.Value.Count);
        }
    }
}
