namespace CanDoIt.TestStudio.Core.Workspace;

/// <summary>Asks the user to choose a folder to open as a workspace.</summary>
/// <remarks>
/// Abstracted for the same reason as the file dialog: the open command lives in the WPF-free
/// ViewModels layer, and tests drive "the user picked X" or "the user cancelled" without a real
/// dialog. The WPF implementation lives in the app project.
/// </remarks>
public interface IFolderDialogService
{
    /// <summary>Prompts for a folder. Returns the chosen path, or null if cancelled.</summary>
    string? PromptOpenFolder();
}
