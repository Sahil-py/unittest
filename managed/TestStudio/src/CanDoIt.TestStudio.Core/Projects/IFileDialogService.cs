namespace CanDoIt.TestStudio.Core.Projects;

/// <summary>
/// Asks the user to choose a project file to open.
/// </summary>
/// <remarks>
/// Abstracted so the open command - which lives in the WPF-free ViewModels layer - can prompt
/// for a file without referencing WPF, and so tests can drive "the user picked X" or "the
/// user cancelled" without a real dialog. The WPF implementation lives in the app project.
/// </remarks>
public interface IFileDialogService
{
    /// <summary>
    /// Prompts for a project file to open.
    /// </summary>
    /// <returns>The chosen path, or null if the user cancelled.</returns>
    string? PromptOpenProject();
}
