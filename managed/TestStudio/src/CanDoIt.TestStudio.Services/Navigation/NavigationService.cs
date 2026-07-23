using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Navigation;

namespace CanDoIt.TestStudio.Services.Navigation;

/// <summary>
/// Shell navigation. Surfaces register themselves as they become available.
/// </summary>
/// <remarks>
/// <para>
/// In Task 2 nothing but Explorer-style tool panes exist, so most navigation targets are
/// simply unavailable. The service still ships now because Stage 5 §6 requires every
/// navigation path to funnel through ONE operation; introducing that funnel after three
/// call sites exist means changing all three.
/// </para>
/// <para>
/// The re-entrancy guard implements the Stage 7 A1 correction: a handler of
/// <see cref="Navigated"/> that navigates again must not recurse. Re-entrant calls are
/// dropped rather than queued, because the user's most recent intent is the one that
/// matters.
/// </para>
/// </remarks>
public sealed class NavigationService : INavigationService
{
    private readonly IDocumentManager _documents;
    private readonly HashSet<WorkspaceSurface> _available = [];

    /// <summary>Where the user has been, most recent on top.</summary>
    private readonly Stack<DocumentKey> _back = new();

    /// <summary>Locations undone by <see cref="GoBack"/>, ready to be re-applied.</summary>
    private readonly Stack<DocumentKey> _forward = new();

    private DocumentKey? _location;
    private bool _navigating;

    /// <summary>Creates the service over the document model it drives.</summary>
    public NavigationService(IDocumentManager documents)
    {
        _documents = documents ?? throw new ArgumentNullException(nameof(documents));
    }

    /// <inheritdoc />
    public event EventHandler<WorkspaceSurface>? Navigated;

    /// <inheritdoc />
    public event EventHandler<DocumentKey>? LocationChanged;

    /// <summary>Declares that <paramref name="surface"/> can now be navigated to.</summary>
    public void RegisterSurface(WorkspaceSurface surface) => _available.Add(surface);

    /// <inheritdoc />
    public DocumentKey? Location => _location;

    /// <inheritdoc />
    public bool CanGoBack => _back.Count > 0;

    /// <inheritdoc />
    public bool CanGoForward => _forward.Count > 0;

    /// <inheritdoc />
    public void OpenDocument(DocumentKey key, OpenMode mode)
    {
        // Re-entrancy guard (Stage 7 A1): a LocationChanged handler that navigates again must
        // not recurse. The most recent intent wins; re-entrant calls are dropped, not queued.
        if (_navigating)
        {
            return;
        }

        _navigating = true;
        try
        {
            _documents.Open(key, mode);

            // Opening the document the user is already on is an activation, not a move: it must
            // not push a duplicate onto history, or Back would appear to do nothing.
            if (_location is { } current && current.Equals(key))
            {
                return;
            }

            if (_location is { } previous)
            {
                _back.Push(previous);
            }

            // A fresh navigation invalidates the forward trail - you cannot redo a path you
            // just departed from (O2: standard back/forward semantics).
            _forward.Clear();
            SetLocation(key);
        }
        finally
        {
            _navigating = false;
        }
    }

    /// <inheritdoc />
    public void GoBack() => Step(_back, _forward);

    /// <inheritdoc />
    public void GoForward() => Step(_forward, _back);

    /// <summary>Moves one step, pushing the current location onto the opposite stack.</summary>
    private void Step(Stack<DocumentKey> from, Stack<DocumentKey> to)
    {
        if (_navigating || from.Count == 0)
        {
            return;
        }

        _navigating = true;
        try
        {
            if (_location is { } current)
            {
                to.Push(current);
            }

            DocumentKey target = from.Pop();

            // The document may have been closed since; Open recreates it. History is by identity,
            // so back/forward survive closing - consistent with best-effort persistence.
            _documents.Open(target, OpenMode.Pinned);
            SetLocation(target);
        }
        finally
        {
            _navigating = false;
        }
    }

    private void SetLocation(DocumentKey key)
    {
        _location = key;
        LocationChanged?.Invoke(this, key);
    }

    /// <inheritdoc />
    public bool NavigateTo(WorkspaceSurface surface)
    {
        if (_navigating || !_available.Contains(surface))
        {
            return false;
        }

        _navigating = true;
        try
        {
            Navigated?.Invoke(this, surface);
            return true;
        }
        finally
        {
            _navigating = false;
        }
    }
}
