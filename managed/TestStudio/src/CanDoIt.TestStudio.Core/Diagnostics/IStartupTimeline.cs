namespace CanDoIt.TestStudio.Core.Diagnostics;

/// <summary>One named point in application startup.</summary>
/// <param name="Name">What completed.</param>
/// <param name="Elapsed">Time since the process began measuring.</param>
public readonly record struct StartupMark(string Name, TimeSpan Elapsed);

/// <summary>
/// Records how long startup phases take.
/// </summary>
/// <remarks>
/// The brief asks for startup timing in Debug builds while warning against premature
/// optimisation - so this MEASURES and does not tune. Recording marks costs one timestamp
/// each and gives a factual baseline; without it, "startup feels slow" is unfalsifiable and
/// the first optimisation attempt is guesswork.
/// </remarks>
public interface IStartupTimeline
{
    /// <summary>Records that <paramref name="name"/> has just completed.</summary>
    void Mark(string name);

    /// <summary>Marks recorded so far, in order.</summary>
    IReadOnlyList<StartupMark> Marks { get; }

    /// <summary>Total elapsed time since measurement began.</summary>
    TimeSpan Total { get; }
}
