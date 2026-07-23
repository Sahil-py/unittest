namespace CanDoIt.TestStudio.Core;

/// <summary>
/// Application-level actions that only the host can perform.
/// </summary>
/// <remarks>
/// Exists so that a command such as Exit can be defined in the ViewModels layer without
/// referencing WPF's Application or the generic host. Without this seam, "File > Exit"
/// would have to live in code-behind, which is where one command starts being defined in
/// two places.
/// </remarks>
public interface IApplicationControl
{
    /// <summary>Begins an orderly shutdown: panes saved, host stopped, process exits.</summary>
    void RequestExit();
}
