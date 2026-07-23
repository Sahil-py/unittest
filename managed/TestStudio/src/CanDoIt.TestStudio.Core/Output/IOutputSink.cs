namespace CanDoIt.TestStudio.Core.Output;

/// <summary>Severity of a line shown in the Output pane.</summary>
public enum OutputSeverity
{
    Trace,
    Information,
    Warning,
    Error
}

/// <summary>
/// Receives lines destined for the Output tool window.
/// </summary>
/// <remarks>
/// The integration point required by the brief's "Output window integration point", kept as
/// a Core contract so that logging can be wired to it WITHOUT the logging configuration
/// knowing anything about WPF or about the pane's ViewModel. A logger provider writes here;
/// the Output pane reads. Neither knows the other exists.
/// </remarks>
public interface IOutputSink
{
    /// <summary>Appends one line. Implementations must be safe to call from any thread.</summary>
    void Write(OutputSeverity severity, string category, string message);
}
