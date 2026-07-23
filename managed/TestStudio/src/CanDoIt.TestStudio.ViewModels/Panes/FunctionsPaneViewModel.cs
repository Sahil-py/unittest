using System.Collections.ObjectModel;
using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Navigation;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Core.Threading;
using CommunityToolkit.Mvvm.ComponentModel;

namespace CanDoIt.TestStudio.ViewModels.Panes;

/// <summary>
/// Function Browser: the functions discovered in the source file currently being viewed, with
/// read-only details for the selected one.
/// </summary>
/// <remarks>
/// <para>
/// It follows the ACTIVE DOCUMENT rather than the Explorer selection, so the list always describes
/// what the user is actually looking at. The code structure comes from <see cref="IAbiProvider"/>;
/// this pane reads it and never parses anything itself.
/// </para>
/// <para>
/// Selecting a function REQUESTS navigation to its source file (Commandment 3) and publishes the
/// selection so other surfaces can react. Read-only throughout: no editing, no generation.
/// </para>
/// </remarks>
public sealed partial class FunctionsPaneViewModel : ToolPaneViewModel
{
    private readonly IAbiProvider _abi;
    private readonly IDocumentManager _documents;
    private readonly INavigationService _navigation;
    private readonly ISelectionContext _selection;
    private readonly IUiDispatcher _dispatcher;

    /// <summary>The subject key of the file currently listed, so identical activations are cheap.</summary>
    private string? _listedSubject;

    /// <summary>Creates the Function Browser.</summary>
    public FunctionsPaneViewModel(
        IAbiProvider abi,
        IDocumentManager documents,
        INavigationService navigation,
        ISelectionContext selection,
        IUiDispatcher dispatcher)
        : base("pane.functions", "Functions")
    {
        _abi = abi ?? throw new ArgumentNullException(nameof(abi));
        _documents = documents ?? throw new ArgumentNullException(nameof(documents));
        _navigation = navigation ?? throw new ArgumentNullException(nameof(navigation));
        _selection = selection ?? throw new ArgumentNullException(nameof(selection));
        _dispatcher = dispatcher ?? throw new ArgumentNullException(nameof(dispatcher));

        _documents.Activated += OnDocumentActivated;
        _documents.Closed += OnDocumentClosed;
        _abi.Changed += OnAbiChanged;

        Refresh();
    }

    /// <summary>Functions in the current file, in source order.</summary>
    public ObservableCollection<IFunctionSymbol> Functions { get; } = [];

    /// <summary>The function whose details are shown, or null when none is chosen.</summary>
    [ObservableProperty]
    private IFunctionSymbol? _selectedFunction;

    /// <summary>The file the list describes, for the pane header line.</summary>
    [ObservableProperty]
    private string _fileName = string.Empty;

    /// <summary>Whether there is anything to show, for switching to the empty state.</summary>
    [ObservableProperty]
    private bool _hasFunctions;

    /// <inheritdoc />
    public override string EmptyStateMessage => "Open a source file to see the functions it declares.";

    partial void OnSelectedFunctionChanged(IFunctionSymbol? value)
    {
        if (value is null)
        {
            return;
        }

        // Publish the selection so any other surface (Properties today) can describe it.
        _selection.Set(new Selection(SelectedKind.Function, value));

        // Navigate to the source location. The file is normally already open and active, in which
        // case this is a no-op activation. Scrolling to the exact line is not implemented yet;
        // the line is reported in the details instead.
        if (value.Location.IsKnown)
        {
            _navigation.OpenDocument(DocumentKey.FunctionSource(value.Location.File), OpenMode.Pinned);
        }
    }

    private void OnDocumentActivated(object? sender, DocumentEventArgs e) => _dispatcher.Post(Refresh);

    private void OnDocumentClosed(object? sender, DocumentEventArgs e) => _dispatcher.Post(Refresh);

    /// <summary>A rebuilt snapshot invalidates what is listed, so re-read it.</summary>
    private void OnAbiChanged(object? sender, EventArgs e) => _dispatcher.Post(() =>
    {
        _listedSubject = null;
        Refresh();
    });

    private void Refresh()
    {
        DocumentEntry? active = _documents.Active;

        // Only a source document has functions; anything else (Welcome, a placeholder) clears.
        if (active is not { } entry || entry.Key.Kind != DocumentKind.FunctionSource)
        {
            Clear();
            return;
        }

        string subject = entry.Key.SubjectKey;
        if (string.Equals(_listedSubject, subject, StringComparison.Ordinal))
        {
            return;   // already showing this file; keep the user's selection intact
        }

        // The document's SubjectKey is a normalised path, and the snapshot indexes units the same
        // way, so it addresses the translation unit directly.
        ITranslationUnit? unit = _abi.Current.FindTranslationUnit(subject);

        _listedSubject = subject;
        SelectedFunction = null;
        Functions.Clear();

        foreach (IFunctionSymbol function in unit?.Functions ?? [])
        {
            Functions.Add(function);
        }

        FileName = unit?.Name ?? string.Empty;
        HasFunctions = Functions.Count > 0;
    }

    private void Clear()
    {
        if (_listedSubject is null && Functions.Count == 0)
        {
            return;
        }

        _listedSubject = null;
        SelectedFunction = null;
        Functions.Clear();
        FileName = string.Empty;
        HasFunctions = false;
    }

    /// <inheritdoc />
    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            _documents.Activated -= OnDocumentActivated;
            _documents.Closed -= OnDocumentClosed;
            _abi.Changed -= OnAbiChanged;
        }

        base.Dispose(disposing);
    }
}
