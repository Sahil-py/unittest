using System;
using System.Windows;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.ViewModels;
using CanDoIt.TestStudio.Views;

namespace CanDoIt.TestStudio.Dialogs
{
    /// <summary>
    /// Shows the toolchain configuration dialog (the app-side of <see cref="IToolchainConfigDialog"/>).
    /// </summary>
    /// <remarks>
    /// A FRESH view model each time, so the dialog edits a working copy and a cancel changes nothing.
    /// The discovered compiler list loads asynchronously after the window opens; the window shows a
    /// dropdown that fills in a moment later rather than blocking the open.
    /// </remarks>
    public sealed class ToolchainConfigDialogService : IToolchainConfigDialog
    {
        private readonly Func<ToolchainConfigViewModel> _viewModelFactory;

        public ToolchainConfigDialogService(Func<ToolchainConfigViewModel> viewModelFactory) =>
            _viewModelFactory = viewModelFactory ?? throw new ArgumentNullException(nameof(viewModelFactory));

        public bool Show()
        {
            ToolchainConfigViewModel viewModel = _viewModelFactory();

            var window = new ToolchainConfigWindow(viewModel)
            {
                Owner = Application.Current?.MainWindow,
            };

            // Load the discovered compilers after the window exists so the open is not blocked on an
            // engine call. The view model marshals the result back to the UI thread itself.
            _ = viewModel.InitializeAsync();

            return window.ShowDialog() == true;
        }
    }
}
