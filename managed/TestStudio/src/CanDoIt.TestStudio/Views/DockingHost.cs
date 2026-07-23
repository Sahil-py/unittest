using System.ComponentModel;
using AvalonDock;
using AvalonDock.Layout;
using CanDoIt.TestStudio.Core.Documents;
using Microsoft.Extensions.Logging;

namespace CanDoIt.TestStudio.Views;

/// <summary>
/// Reflects the document model into AvalonDock's document well, and reports the user's gestures
/// back to it.
/// </summary>
/// <remarks>
/// <para>
/// THIS TYPE TRANSLATES; IT DECIDES NOTHING. Every policy - what may open, what is reused, what
/// happens to a dirty document, which tab takes focus next - lives in <see cref="IDocumentManager"/>,
/// where it is unit-testable without WPF. If a conditional expressing intent ever appears here,
/// the seam has been lost: document behaviour stops being testable and AvalonDock becomes
/// impossible to replace.
/// </para>
/// <para>
/// This is the ONLY place documents meet AvalonDock.
/// </para>
/// </remarks>
public sealed class DockingHost : IDisposable
{
    private readonly DockingManager _dockingManager;
    private readonly IDocumentManager _documents;
    private readonly ILogger<DockingHost> _logger;

    /// <summary>Live map from document identity to the AvalonDock element showing it.</summary>
    /// <remarks>
    /// Entries are removed on close. A stale entry would keep a closed document alive for the
    /// life of the process - the docking-map leak identified in the Stage 12 review (M2).
    /// </remarks>
    private readonly Dictionary<DocumentKey, LayoutDocument> _hosted = [];

    /// <summary>
    /// Keys whose close originated from the user's own tab gesture.
    /// </summary>
    /// <remarks>
    /// ECHO SUPPRESSION. A user close travels view → model, and the model then raises Closed,
    /// which would send the host back to remove an element AvalonDock is already removing. The
    /// same feedback shape previously produced a real defect in the pane-visibility sync, so it
    /// is guarded explicitly rather than discovered again.
    /// </remarks>
    private readonly HashSet<DocumentKey> _closingFromView = [];

    private bool _disposed;

    /// <summary>Attaches the host to a docking manager and a document model.</summary>
    public DockingHost(
        DockingManager dockingManager,
        IDocumentManager documents,
        ILogger<DockingHost> logger)
    {
        _dockingManager = dockingManager ?? throw new ArgumentNullException(nameof(dockingManager));
        _documents = documents ?? throw new ArgumentNullException(nameof(documents));
        _logger = logger ?? throw new ArgumentNullException(nameof(logger));

        _documents.Opened += OnDocumentOpened;
        _documents.Closed += OnDocumentClosed;
        _documents.Activated += OnDocumentActivated;

        // Adopt anything already open, so attach order does not matter.
        foreach (DocumentEntry entry in _documents.Documents)
        {
            Add(entry.Document);
        }
    }

    // ----- model → view -----

    private void OnDocumentOpened(object? sender, DocumentEventArgs e)
    {
        DocumentEntry? entry = Find(e.Key);
        if (entry is not null)
        {
            Add(entry.Value.Document);
        }
    }

    private void OnDocumentClosed(object? sender, DocumentEventArgs e)
    {
        // If the user closed the tab, AvalonDock is already removing it; removing it again here
        // would be redundant at best and reentrant at worst.
        if (_closingFromView.Contains(e.Key))
        {
            _hosted.Remove(e.Key);
            return;
        }

        if (_hosted.Remove(e.Key, out LayoutDocument? hosted))
        {
            hosted.Closing -= OnHostedClosing;
            hosted.Close();
        }
    }

    private void OnDocumentActivated(object? sender, DocumentEventArgs e)
    {
        if (_hosted.TryGetValue(e.Key, out LayoutDocument? hosted))
        {
            hosted.IsSelected = true;
            hosted.IsActive = true;
        }
    }

    private void Add(IDocument document)
    {
        if (_hosted.ContainsKey(document.Key))
        {
            return;
        }

        LayoutDocumentPane? pane = FindDocumentPane();
        if (pane is null)
        {
            // The layout has no document well - a layout defect, not a user error. Report it
            // rather than silently dropping the document.
            _logger.LogError("No LayoutDocumentPane in the layout; cannot host {Key}.", document.Key);
            return;
        }

        var hosted = new LayoutDocument
        {
            ContentId = document.Key.ToString(),
            Title = document.Title,
            Content = document,       // rendered by the template selector
            CanClose = true,
        };

        hosted.Closing += OnHostedClosing;

        _hosted[document.Key] = hosted;
        pane.Children.Add(hosted);
    }

    // ----- view → model -----

    /// <summary>
    /// The user clicked a tab's close button.
    /// </summary>
    /// <remarks>
    /// The decision belongs to the model: if it declines - a dirty document whose prompt was
    /// cancelled - the gesture is vetoed and the tab stays. The host does not know or care why.
    /// </remarks>
    private void OnHostedClosing(object? sender, CancelEventArgs e)
    {
        if (sender is not LayoutDocument hosted ||
            hosted.Content is not IDocument document)
        {
            return;
        }

        DocumentKey key = document.Key;
        _closingFromView.Add(key);
        try
        {
            bool closed = _documents.Close(key);
            e.Cancel = !closed;

            if (closed)
            {
                hosted.Closing -= OnHostedClosing;
                _hosted.Remove(key);
            }
        }
        finally
        {
            _closingFromView.Remove(key);
        }
    }

    // ----- helpers -----

    private DocumentEntry? Find(DocumentKey key)
    {
        foreach (DocumentEntry entry in _documents.Documents)
        {
            if (entry.Key.Equals(key))
            {
                return entry;
            }
        }

        return null;
    }

    private LayoutDocumentPane? FindDocumentPane() =>
        _dockingManager.Layout?.Descendents().OfType<LayoutDocumentPane>().FirstOrDefault();

    /// <inheritdoc />
    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }

        _disposed = true;

        _documents.Opened -= OnDocumentOpened;
        _documents.Closed -= OnDocumentClosed;
        _documents.Activated -= OnDocumentActivated;

        foreach (LayoutDocument hosted in _hosted.Values)
        {
            hosted.Closing -= OnHostedClosing;
        }

        _hosted.Clear();
    }
}
