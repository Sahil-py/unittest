using CanDoIt.TestStudio.Core.Projects;
using Microsoft.Win32;

namespace CanDoIt.TestStudio.Dialogs;

/// <summary>WPF implementation of <see cref="IFileDialogService"/> using the OS open dialog.</summary>
/// <remarks>
/// The only place the WPF file dialog is touched, kept behind the Core interface so the open
/// command and its tests never depend on it. The filter names the project document extension
/// so the user is steered to the right file type.
/// </remarks>
public sealed class WpfFileDialogService : IFileDialogService
{
    /// <inheritdoc />
    public string? PromptOpenProject()
    {
        var dialog = new OpenFileDialog
        {
            Title = "Open Project",
            Filter = "CanDoIt Project (*.cdiproj)|*.cdiproj|All files (*.*)|*.*",
            CheckFileExists = true,
        };

        // ShowDialog returns true only on an explicit choice; null/false is a cancel, which
        // the command treats as a normal no-op rather than a failure.
        return dialog.ShowDialog() == true ? dialog.FileName : null;
    }
}
