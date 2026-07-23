using System.Collections.ObjectModel;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Core.Snapshot;
using CanDoIt.TestStudio.Core.Threading;
using CanDoIt.TestStudio.Core.Workspace;
using CommunityToolkit.Mvvm.ComponentModel;

namespace CanDoIt.TestStudio.ViewModels.Panes;

/// <summary>One metadata row in the Properties pane.</summary>
public readonly record struct PropertyRow(string Name, string Value);

/// <summary>
/// Properties: read-only metadata for the current selection (Stage 5 §1 - never an editor).
/// </summary>
/// <remarks>
/// <para>
/// It observes <see cref="ISelectionContext"/> and rebuilds its rows from the selected
/// snapshot record. It reaches the Explorer's selection through the shared context, never
/// through the Explorer's ViewModels, so the two panes stay decoupled.
/// </para>
/// <para>
/// Each node kind exposes only the properties relevant to it (Stage 7 task). The rows are
/// derived from the immutable snapshot record, so nothing here can edit the model.
/// </para>
/// </remarks>
public sealed partial class PropertiesPaneViewModel : ToolPaneViewModel
{
    private readonly ISelectionContext _selection;
    private readonly IUiDispatcher _dispatcher;

    /// <summary>Creates the Properties pane.</summary>
    public PropertiesPaneViewModel(ISelectionContext selection, IUiDispatcher dispatcher)
        : base("pane.properties", "Properties")
    {
        _selection = selection ?? throw new ArgumentNullException(nameof(selection));
        _dispatcher = dispatcher ?? throw new ArgumentNullException(nameof(dispatcher));

        _selection.Changed += OnSelectionChanged;
        Rebuild(_selection.Current);
    }

    /// <summary>The metadata rows for the current selection.</summary>
    public ObservableCollection<PropertyRow> Rows { get; } = [];

    /// <summary>A heading naming what is selected, e.g. "Function".</summary>
    [ObservableProperty]
    private string _header = string.Empty;

    /// <summary>Whether anything is selected, for switching between rows and empty state.</summary>
    [ObservableProperty]
    private bool _hasSelection;

    /// <inheritdoc />
    public override string EmptyStateMessage => "Nothing selected.";

    private void OnSelectionChanged(object? sender, Selection? selection) =>
        _dispatcher.Post(() => Rebuild(selection));

    private void Rebuild(Selection? selection)
    {
        Rows.Clear();
        HasSelection = selection is not null;

        if (selection is null)
        {
            Header = string.Empty;
            return;
        }

        Header = selection.Kind.ToString();

        // Each kind contributes only its own relevant fields. A switch on the immutable
        // record keeps the mapping in one readable place; there is no reflection and no
        // shared "property bag" that would blur which fields belong to which kind.
        switch (selection.Model)
        {
            case ProjectSnapshot project:
                Add("Name", project.Name);
                Add("Path", project.Path);
                Add("Environments", project.Environments.Count.ToString());
                Add("Units", project.UnitCount.ToString());
                break;

            case EnvironmentSnapshot environment:
                Add("Name", environment.Name);
                Add("Toolchain", environment.Toolchain);
                Add("Units", environment.Units.Count.ToString());
                break;

            case UnitSnapshot unit:
                Add("Name", unit.Name);
                Add("Path", unit.Path);
                Add("Role", RoleText(unit.Role));
                Add("Functions", unit.Functions.Count.ToString());
                break;

            case FunctionSnapshot function:
                Add("Name", function.Name);
                Add("Signature", function.Signature);
                Add("Complexity", function.Complexity.ToString());
                Add("Tests", function.Tests.Count.ToString());
                break;

            case TestSnapshot test:
                Add("Name", test.Name);
                Add("Category", test.Category);
                Add("Last result", ResultText(test.LastResult));
                break;

            case Core.Abi.IFunctionSymbol function:
                Add("Name", function.Name);
                Add("Return type", function.ReturnType);
                Add("Parameters", function.Parameters.Count.ToString());
                Add("Signature", function.Signature);
                if (function.Location.IsKnown)
                {
                    Add("File", System.IO.Path.GetFileName(function.Location.File));
                    Add("Line", function.Location.Line.ToString());
                }
                break;

            case WorkspaceItem item:
                Add("Name", item.Name);
                Add("Path", item.FullPath);
                if (item.Kind == WorkspaceItemKind.File && item.Extension.Length > 0)
                {
                    Add("Type", item.Extension);
                }
                break;
        }
    }

    private void Add(string name, string value) => Rows.Add(new PropertyRow(name, value));

    private static string RoleText(UnitRole role) => role switch
    {
        UnitRole.UnitUnderTest => "Unit under test",
        UnitRole.Stub => "Stubbed",
        UnitRole.Exclude => "Excluded",
        _ => role.ToString()
    };

    private static string ResultText(TestResult result) => result switch
    {
        TestResult.Passed => "Passed",
        TestResult.Failed => "Failed",
        TestResult.Error => "Error",
        TestResult.Skipped => "Skipped",
        _ => "Not run"
    };

    /// <inheritdoc />
    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            _selection.Changed -= OnSelectionChanged;
        }

        base.Dispose(disposing);
    }
}
