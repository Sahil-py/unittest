namespace CanDoIt.TestStudio.Core.Engine;

/// <summary>
/// Shows the compiler/toolchain configuration dialog.
/// </summary>
/// <remarks>
/// An abstraction so the command layer (which lives above WPF) can open the dialog without
/// referencing a Window - the same pattern the file and folder dialog services use. The app
/// implements it by resolving the dialog's view model, showing the window modally, and letting the
/// view model commit its edits to <see cref="IToolchainService"/>.
/// </remarks>
public interface IToolchainConfigDialog
{
    /// <summary>Opens the configuration dialog modally. Returns true if the user saved.</summary>
    bool Show();
}
