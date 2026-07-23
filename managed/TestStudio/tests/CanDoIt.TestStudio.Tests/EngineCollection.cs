using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Test classes that drive the REAL native engine. Members of this collection never run
/// concurrently with each other.
/// </summary>
/// <remarks>
/// <para>
/// THE ENGINE IS PROCESS-GLOBAL AND SINGLE-THREADED. <c>EngineGateway</c> is what keeps access to
/// it serialised - but it does so per INSTANCE, and ten test classes each construct their own.
/// xunit runs test classes in parallel by default, so nothing prevented ten gateways from driving
/// one native engine at once. That is a race, and it presented as the suite's long-standing
/// intermittent failure: a test that passes alone and occasionally fails in a full run.
/// </para>
/// <para>
/// An earlier investigation looked at this and concluded parallelism was not the cause. That
/// conclusion came from measuring RUN DURATION spread with parallelism on and off - the wrong
/// measurement. Duration variance and a race are different phenomena, and a race can be present in
/// runs of identical length. The mechanism above is documented in the source (the gateway's own
/// remarks say the engine is single-threaded) and was there the whole time.
/// </para>
/// <para>
/// SCOPED DELIBERATELY. Only engine-touching classes join; the other ~250 tests still run in
/// parallel, so the fast loop stays fast. Disabling parallelism suite-wide would trade an 8-second
/// run for a much longer one to fix a problem confined to ten classes.
/// </para>
/// <para>
/// NOT PROVEN BY ABSENCE. A green run after this change is not evidence the race is gone - the
/// failure was always intermittent. What justifies the change is the mechanism, not a passing run.
/// </para>
/// </remarks>
[CollectionDefinition(Name, DisableParallelization = true)]
public sealed class EngineCollection
{
    /// <summary>The collection name applied to every engine-touching test class.</summary>
    public const string Name = "native-engine";
}
