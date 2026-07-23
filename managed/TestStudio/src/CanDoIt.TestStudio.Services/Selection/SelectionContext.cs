using CanDoIt.TestStudio.Core.Selection;

// Namespace deliberately does NOT end in ".Selection": that segment would shadow the
// Core.Selection.Selection TYPE within this file and make every reference ambiguous.
namespace CanDoIt.TestStudio.Services;

/// <summary>Default <see cref="ISelectionContext"/>: one selection, observed by many.</summary>
/// <remarks>
/// The re-entrancy guard is the Stage 7 (A1) correction in concrete form: a listener that
/// reacts to a selection by selecting something else must not drive the notification
/// recursively. Re-entrant sets are dropped, because the outermost caller's intent is the
/// one the user expressed.
/// </remarks>
public sealed class SelectionContext : ISelectionContext
{
    private bool _notifying;

    /// <inheritdoc />
    public Selection? Current { get; private set; }

    /// <inheritdoc />
    public event EventHandler<Selection?>? Changed;

    /// <inheritdoc />
    public void Set(Selection? selection)
    {
        // Unchanged selection raises nothing: re-selecting the same node on every tree
        // mouse-move would otherwise churn the Properties pane pointlessly.
        if (Equals(Current, selection) || _notifying)
        {
            return;
        }

        Current = selection;

        _notifying = true;
        try
        {
            Changed?.Invoke(this, selection);
        }
        finally
        {
            _notifying = false;
        }
    }
}
