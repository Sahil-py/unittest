using System.Collections.ObjectModel;
using CanDoIt.TestStudio.Core.Output;
using CanDoIt.TestStudio.Core.Threading;

namespace CanDoIt.TestStudio.ViewModels.Panes;

/// <summary>One line in the Output pane.</summary>
/// <param name="Severity">How the line is classified.</param>
/// <param name="Category">Where it came from, usually a logger category.</param>
/// <param name="Message">The text.</param>
public readonly record struct OutputLine(OutputSeverity Severity, string Category, string Message);

/// <summary>
/// Output: the raw log, and the sink that logging writes into.
/// </summary>
/// <remarks>
/// <para>
/// This pane IS the <see cref="IOutputSink"/>. The alternative - a separate sink that the
/// pane subscribes to - would add an event subscription from a long-lived logging provider
/// to a pane, which is exactly the leak shape Stage 7 (W1) called the primary WPF leak.
/// Having the pane implement the interface means the logging provider holds the pane
/// directly, and there is no subscription to forget to remove.
/// </para>
/// <para>
/// THE LINE BUFFER IS BOUNDED. An engineering session runs for hours and analysis is
/// chatty; an unbounded collection is a slow leak that ends as an out-of-memory crash late
/// in the day, after the user has done a lot of unsaved work. Discarding the oldest lines
/// is the right trade: recent output is what anyone reads.
/// </para>
/// </remarks>
public sealed class OutputPaneViewModel : ToolPaneViewModel, IOutputSink
{
    /// <summary>
    /// Maximum retained lines. Chosen to comfortably exceed what anyone scrolls back
    /// through while staying trivial in memory (~10k short strings).
    /// </summary>
    public const int MaximumLines = 10_000;

    private readonly IUiDispatcher _dispatcher;

    /// <summary>Creates the Output pane.</summary>
    /// <param name="dispatcher">Marshals writes from background threads onto the UI thread.</param>
    public OutputPaneViewModel(IUiDispatcher dispatcher)
        : base("pane.output", "Output")
    {
        _dispatcher = dispatcher ?? throw new ArgumentNullException(nameof(dispatcher));
    }

    /// <summary>The retained lines, oldest first.</summary>
    public ObservableCollection<OutputLine> Lines { get; } = [];

    /// <inheritdoc />
    public override string EmptyStateMessage => "No output yet.";

    /// <inheritdoc />
    /// <remarks>
    /// Safe to call from any thread, which matters because logging providers write from
    /// wherever the logged work happened. When already on the UI thread the append runs
    /// inline rather than being queued, so a burst of startup logging does not schedule
    /// thousands of dispatcher callbacks.
    /// </remarks>
    public void Write(OutputSeverity severity, string category, string message)
    {
        OutputLine line = new(severity, category ?? string.Empty, message ?? string.Empty);

        if (_dispatcher.IsOnUiThread)
        {
            Append(line);
        }
        else
        {
            _dispatcher.Post(() => Append(line));
        }
    }

    private void Append(OutputLine line)
    {
        // Trim BEFORE adding so the collection never momentarily exceeds the cap; a
        // virtualizing list bound to it then never sees an out-of-range transient.
        while (Lines.Count >= MaximumLines)
        {
            Lines.RemoveAt(0);
        }

        Lines.Add(line);
    }
}
