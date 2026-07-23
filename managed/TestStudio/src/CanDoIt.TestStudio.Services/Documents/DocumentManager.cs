using CanDoIt.TestStudio.Core.Documents;

namespace CanDoIt.TestStudio.Services.Documents;

/// <summary>
/// Default <see cref="IDocumentManager"/>: a pure model of the open-document set.
/// </summary>
/// <remarks>
/// <para>
/// NO WPF, BY DESIGN. This assembly targets net8.0, so WPF is not merely avoided here - it is
/// unreachable. Every rule in the UX contract about documents is therefore expressible as a unit
/// test, which is why this component is built and tested before anything depends on it.
/// </para>
/// <para>
/// Ordering matters throughout: entries are held in tab order, and a replaced entry keeps its
/// index so promoting a preview never reorders the tab strip under the user's cursor.
/// </para>
/// </remarks>
public sealed class DocumentManager : IDocumentManager
{
    private readonly IReadOnlyList<IDocumentFactory> _factories;
    private readonly IDocumentCloseGuard _closeGuard;
    private readonly List<DocumentEntry> _entries = [];

    /// <summary>Guards against re-entrant closing when a user gesture races a programmatic close.</summary>
    private readonly HashSet<DocumentKey> _closing = [];

    /// <summary>Creates a manager over the given document factories.</summary>
    /// <param name="factories">One or more factories; the first that accepts a kind creates it.</param>
    /// <param name="closeGuard">Consulted before closing dirty documents.</param>
    public DocumentManager(IEnumerable<IDocumentFactory> factories, IDocumentCloseGuard closeGuard)
    {
        ArgumentNullException.ThrowIfNull(factories);
        _factories = factories.ToArray();
        _closeGuard = closeGuard ?? throw new ArgumentNullException(nameof(closeGuard));
    }

    /// <inheritdoc />
    public IReadOnlyList<DocumentEntry> Documents => _entries.ToArray();

    /// <inheritdoc />
    public DocumentEntry? Active
    {
        get
        {
            int index = _entries.FindIndex(e => e.IsActive);
            return index < 0 ? null : _entries[index];
        }
    }

    /// <inheritdoc />
    public event EventHandler<DocumentEventArgs>? Opened;

    /// <inheritdoc />
    public event EventHandler<DocumentEventArgs>? Closed;

    /// <inheritdoc />
    public event EventHandler<DocumentEventArgs>? Activated;

    /// <inheritdoc />
    public event EventHandler<DocumentEventArgs>? ModeChanged;

    /// <inheritdoc />
    public DocumentEntry Open(DocumentKey key, OpenMode mode)
    {
        int existing = IndexOf(key);
        if (existing >= 0)
        {
            // Already open: activate it, promoting if the caller asked for a stronger mode.
            // Opening never duplicates, which is what makes "go to source" from two different
            // places land on one tab.
            if (mode == OpenMode.Pinned && _entries[existing].Mode == OpenMode.Preview)
            {
                Promote(existing);
            }

            SetActive(existing);
            return _entries[existing];
        }

        // A new preview evicts the previous occupant of the preview slot. Done BEFORE creating
        // the newcomer so the well never momentarily holds two previews.
        if (mode == OpenMode.Preview)
        {
            EvictPreview();
        }

        IDocument document = Create(key);
        _entries.Add(new DocumentEntry(document, mode, IsActive: false));

        Opened?.Invoke(this, new DocumentEventArgs(key));
        SetActive(_entries.Count - 1);

        return _entries[IndexOf(key)];
    }

    /// <inheritdoc />
    public void Activate(DocumentKey key)
    {
        int index = IndexOf(key);
        if (index >= 0)
        {
            SetActive(index);
        }
    }

    /// <inheritdoc />
    public void NotifyEdited(DocumentKey key)
    {
        int index = IndexOf(key);
        if (index >= 0 && _entries[index].Mode == OpenMode.Preview)
        {
            Promote(index);
        }
    }

    /// <inheritdoc />
    public bool Close(DocumentKey key) => CloseMany([key]);

    /// <inheritdoc />
    public bool CloseMany(IEnumerable<DocumentKey> keys)
    {
        ArgumentNullException.ThrowIfNull(keys);

        // Resolve to the entries that are actually open and not already closing. Re-entrancy is
        // real: a user can click a tab's X while a programmatic close is mid-flight.
        List<DocumentKey> targets = keys
            .Distinct()
            .Where(k => IndexOf(k) >= 0 && !_closing.Contains(k))
            .ToList();

        if (targets.Count == 0)
        {
            return false;
        }

        // ONE consent for the whole operation, covering every dirty document among the targets.
        // Closing a project with six dirty editors must ask once, not six times.
        IReadOnlyList<IDocument> dirty = targets
            .Select(k => _entries[IndexOf(k)].Document)
            .Where(d => d.CanSave && d.IsDirty)
            .ToArray();

        if (dirty.Count > 0 && !_closeGuard.ConfirmClose(dirty))
        {
            return false;   // all-or-nothing: nothing closed
        }

        foreach (DocumentKey key in targets)
        {
            _closing.Add(key);
            try
            {
                int index = IndexOf(key);
                if (index < 0)
                {
                    continue;
                }

                DocumentEntry entry = _entries[index];
                bool wasActive = entry.IsActive;
                _entries.RemoveAt(index);

                // Dispose in the same operation as the removal (Stage 9 §2.2). Deferring it is
                // how subscriptions outlive their documents.
                entry.Document.Dispose();
                Closed?.Invoke(this, new DocumentEventArgs(key));

                if (wasActive)
                {
                    ActivateNeighbourOf(index);
                }
            }
            finally
            {
                _closing.Remove(key);
            }
        }

        return true;
    }

    /// <summary>Finds the index of a key, or -1.</summary>
    private int IndexOf(DocumentKey key) => _entries.FindIndex(e => e.Key.Equals(key));

    /// <summary>Creates a document via the first factory that accepts its kind.</summary>
    private IDocument Create(DocumentKey key)
    {
        foreach (IDocumentFactory factory in _factories)
        {
            if (factory.CanCreate(key.Kind))
            {
                return factory.Create(key)
                    ?? throw new InvalidOperationException($"Factory returned null for {key}.");
            }
        }

        // A missing factory is a composition error, not a user error. Failing loudly here turns
        // it into a startup/dev-time failure rather than a tab that renders as nothing.
        throw new InvalidOperationException(
            $"No document factory is registered for kind '{key.Kind}'.");
    }

    /// <summary>Closes whatever currently holds the preview slot, if anything.</summary>
    /// <remarks>
    /// A preview can never be dirty - the first edit promotes it - so eviction needs no consent
    /// and cannot lose work. That invariant is why promotion must precede the edit.
    /// </remarks>
    private void EvictPreview()
    {
        int index = _entries.FindIndex(e => e.Mode == OpenMode.Preview);
        if (index < 0)
        {
            return;
        }

        DocumentEntry entry = _entries[index];
        bool wasActive = entry.IsActive;

        _entries.RemoveAt(index);
        entry.Document.Dispose();
        Closed?.Invoke(this, new DocumentEventArgs(entry.Key));

        if (wasActive)
        {
            ActivateNeighbourOf(index);
        }
    }

    /// <summary>Promotes the entry at <paramref name="index"/> to pinned, preserving tab order.</summary>
    private void Promote(int index)
    {
        DocumentEntry entry = _entries[index];
        _entries[index] = entry with { Mode = OpenMode.Pinned };
        ModeChanged?.Invoke(this, new DocumentEventArgs(entry.Key));
    }

    /// <summary>Makes one entry active and clears the flag on every other.</summary>
    private void SetActive(int index)
    {
        if (index < 0 || index >= _entries.Count || _entries[index].IsActive)
        {
            return;
        }

        for (int i = 0; i < _entries.Count; i++)
        {
            bool shouldBeActive = i == index;
            if (_entries[i].IsActive != shouldBeActive)
            {
                _entries[i] = _entries[i] with { IsActive = shouldBeActive };
            }
        }

        Activated?.Invoke(this, new DocumentEventArgs(_entries[index].Key));
    }

    /// <summary>
    /// Activates the tab that takes the place of a closed one.
    /// </summary>
    /// <remarks>
    /// Focus moves to the document that slid into the closed one's position, or to the last tab
    /// if the closed one was at the end - the behaviour every tabbed editor has, and the reason
    /// closing a run of tabs does not bounce focus across the strip.
    /// </remarks>
    private void ActivateNeighbourOf(int closedIndex)
    {
        if (_entries.Count == 0)
        {
            return;
        }

        SetActive(Math.Min(closedIndex, _entries.Count - 1));
    }
}
