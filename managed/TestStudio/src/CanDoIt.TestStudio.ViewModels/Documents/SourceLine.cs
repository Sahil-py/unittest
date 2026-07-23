using CanDoIt.TestStudio.Core.Engine;
using CommunityToolkit.Mvvm.ComponentModel;

namespace CanDoIt.TestStudio.ViewModels.Documents;

/// <summary>
/// A coverage scope the source overlay can show: the aggregate of all tests, or one specific test.
/// </summary>
/// <remarks>
/// A record for value equality, so the source view can preserve the user's selection across a
/// scope-list rebuild. <see cref="TestIndex"/> and <see cref="CutName"/> are null for the aggregate.
/// </remarks>
public sealed record CoverageScope(string Label, string? CutName, int? TestIndex)
{
    /// <summary>The union of every test's coverage - the default scope.</summary>
    public static CoverageScope Aggregate { get; } = new("All tests", null, null);

    /// <summary>Shown in the scope selector.</summary>
    public override string ToString() => Label;
}

/// <summary>
/// One line of a source file, with its number, text, and coverage state (once measured).
/// </summary>
/// <remarks>
/// <see cref="Coverage"/> is observable and starts null: coverage is unknown until a function in
/// this file has been generated for and run. When a run completes the line gains a state and the
/// overlay colours it - green covered, amber partial, red uncovered. A line with no probe stays
/// null and is left unpainted, because not every line is instrumentable and colouring it would
/// imply a coverage claim the engine never made.
/// </remarks>
public sealed partial class SourceLine : ObservableObject
{
    /// <summary>Creates a line.</summary>
    public SourceLine(int number, string text)
    {
        Number = number;
        Text = text;
    }

    /// <summary>1-based line number, shown in the gutter.</summary>
    public int Number { get; }

    /// <summary>The line's text (never wrapped in the view).</summary>
    public string Text { get; }

    /// <summary>Coverage state, or null when the line has no probe / nothing has been measured.</summary>
    [ObservableProperty]
    private CoverageState? _coverage;
}
