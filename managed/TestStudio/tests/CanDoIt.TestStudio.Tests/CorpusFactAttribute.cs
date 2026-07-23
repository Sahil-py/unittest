using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Marks a test that analyses a REAL corpus (SAS_ECU, the GCC corpus, a full ECU workspace) rather
/// than a fixture. Runs only when <c>CDI_CORPUS=1</c>; otherwise it is SKIPPED WITH A REASON.
/// </summary>
/// <remarks>
/// <para>
/// Four such tests accounted for 509 of the suite's 520 seconds - the other 244 tests together cost
/// about eleven. Measured, not estimated: the per-test breakdown came from a trx run. Paying eight
/// minutes on every iteration to re-analyse a corpus that changes only when the engine's analysis
/// changes is the wrong trade during feature work.
/// </para>
/// <para>
/// This mirrors a decision the native suite already made: its SAS_ECU sweeps are opt-in behind
/// <c>--sas</c>. Same reasoning, same default, now on both sides of the seam.
/// </para>
/// <para>
/// THE IMPORTANT PART IS THE SKIP, NOT THE SPEED. A corpus test that simply vanished from the
/// default run would be indistinguishable from one that passed - and "produces less than it should,
/// quietly" is this project's characteristic failure, the one the ground-truth work exists to catch.
/// So these report as Skipped with the reason attached and the opt-in printed. A run without them
/// is visibly a partial run.
/// </para>
/// <para>
/// They are not optional. They are the only tests that exercise real preprocessor/include behaviour
/// at scale, and they must pass before any milestone is called done - see
/// <c>docs/Testing-Fast-Loop.md</c>.
/// </para>
/// </remarks>
public sealed class CorpusFactAttribute : FactAttribute
{
    public CorpusFactAttribute()
    {
        if (System.Environment.GetEnvironmentVariable("CDI_CORPUS") != "1")
        {
            Skip = "Corpus test: set CDI_CORPUS=1 to run. Excluded from the fast loop by default "
                 + "because it analyses a real ECU corpus (~2 min). MUST pass before a milestone.";
        }
    }
}
