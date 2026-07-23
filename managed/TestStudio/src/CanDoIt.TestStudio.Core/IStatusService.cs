namespace CanDoIt.TestStudio.Core;

/// <summary>
/// The application's single line of ambient status text (the status bar's left segment).
/// </summary>
/// <remarks>
/// A tiny shared channel so a long-running action - opening a project - can report "Opening…"
/// then "Ready" or a failure reason, and the status bar reflects it, without the action
/// holding a reference to the shell ViewModel. Stage 5.1 §10: the status bar is ambient truth,
/// and this is where that truth is written.
/// </remarks>
public interface IStatusService
{
    /// <summary>The current status text.</summary>
    string Text { get; }

    /// <summary>Sets the status text and notifies observers.</summary>
    void Set(string text);

    /// <summary>Raised after <see cref="Text"/> changes.</summary>
    event EventHandler? Changed;
}
