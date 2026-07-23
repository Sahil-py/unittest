using System;
using System.Windows;
using CanDoIt.TestStudio.ViewModels;
using Microsoft.Win32;

namespace CanDoIt.TestStudio.Views
{
    /// <summary>
    /// The compiler/toolchain configuration dialog. A thin view over
    /// <see cref="ToolchainConfigViewModel"/>: the view model owns all the logic; the code-behind
    /// only translates two window gestures (Browse, Cancel) and closes on a successful Save.
    /// </summary>
    public partial class ToolchainConfigWindow : Window
    {
        private readonly ToolchainConfigViewModel _viewModel;

        public ToolchainConfigWindow(ToolchainConfigViewModel viewModel)
        {
            _viewModel = viewModel ?? throw new ArgumentNullException(nameof(viewModel));
            InitializeComponent();
            DataContext = _viewModel;

            // The view model raises Saved after it has committed the configuration; the dialog then
            // closes with a positive result. Nothing here decides WHETHER to save - that is the
            // command's CanExecute (a compiler must be chosen).
            _viewModel.Saved += OnSaved;
        }

        private void OnSaved(object? sender, EventArgs e)
        {
            DialogResult = true;
            Close();
        }

        private void OnBrowseCompiler(object sender, RoutedEventArgs e)
        {
            var dialog = new OpenFileDialog
            {
                Title = "Select the compiler executable",
                Filter = "Executables (*.exe)|*.exe|All files (*.*)|*.*",
            };
            if (dialog.ShowDialog(this) == true)
            {
                _viewModel.CompilerPath = dialog.FileName;
            }
        }

        private void OnCancel(object sender, RoutedEventArgs e)
        {
            DialogResult = false;
            Close();
        }

        protected override void OnClosed(EventArgs e)
        {
            _viewModel.Saved -= OnSaved;
            base.OnClosed(e);
        }
    }
}
