using CanDoIt.TestStudio.Core.Workspace;
using Microsoft.Win32;

namespace CanDoIt.TestStudio.Dialogs;

/// <summary>WPF implementation of <see cref="IFolderDialogService"/> using the OS folder picker.</summary>
/// <remarks>
/// The only place the WPF folder dialog is touched, kept behind the Core interface so the open
/// command and its tests never depend on it. Uses <see cref="OpenFolderDialog"/> (WPF, .NET 8).
/// </remarks>
public sealed class WpfFolderDialogService : IFolderDialogService
{
    /// <inheritdoc />
    public string? PromptOpenFolder()
    {
        var dialog = new OpenFolderDialog
        {
            Title = "Open Folder",
        };

        return dialog.ShowDialog() == true ? dialog.FolderName : null;
    }
}
