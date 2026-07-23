using CommunityToolkit.Mvvm.ComponentModel;

namespace CanDoIt.TestStudio.ViewModels.Panes;

/// <summary>
/// Base for every dockable tool window in the shell.
/// </summary>
/// <remarks>
/// <para>
/// <see cref="ContentId"/> is the contract with the docking framework's layout serializer:
/// a saved layout refers to panes by this string, so it must be STABLE ACROSS RELEASES.
/// Renaming one silently orphans that pane in every user's saved layout - the pane
/// disappears and cannot be restored without resetting the whole arrangement. Treat these
/// values as persisted data, because they are.
/// </para>
/// <para>
/// Panes are <see cref="IDisposable"/> from the outset. Stage 7 (W1) identified event
/// subscriptions from long-lived services to shorter-lived ViewModels as the primary WPF
/// leak, and the shell will churn panes as workspace modes show and hide them. Giving every
/// pane a disposal hook now means later panes have somewhere obvious to unsubscribe, rather
/// than the pattern having to be retrofitted.
/// </para>
/// </remarks>
public abstract partial class ToolPaneViewModel : ObservableObject, IDisposable
{
    private bool _disposed;

    /// <summary>Creates a pane.</summary>
    /// <param name="contentId">Stable layout identity. See the remarks on persistence.</param>
    /// <param name="title">Header text, in approved terminology (Commandment 16).</param>
    protected ToolPaneViewModel(string contentId, string title)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(contentId);
        ArgumentException.ThrowIfNullOrWhiteSpace(title);

        ContentId = contentId;
        Title = title;
    }

    /// <summary>Stable identity used by the layout serializer.</summary>
    public string ContentId { get; }

    /// <summary>Header text shown on the pane and its tab.</summary>
    public string Title { get; }

    /// <summary>
    /// Whether the pane is currently on screen. REFLECTS the dock; it does not command it.
    /// </summary>
    /// <remarks>
    /// Setting this true does NOT show the pane - call <see cref="RequestShow"/> for that. This
    /// flag exists so the View menu's tick can mirror reality. Driving visibility through it was
    /// the source of a long-lived defect: the setter suppresses notification when the value is
    /// unchanged, so asking for an already-"visible" pane did nothing at all.
    /// </remarks>
    [ObservableProperty]
    private bool _isVisible = true;

    /// <summary>Raised when something asks for this pane to be brought on screen.</summary>
    public event EventHandler? ShowRequested;

    /// <summary>Asks for this pane to be shown, wherever it currently is.</summary>
    public void RequestShow() => ShowRequested?.Invoke(this, EventArgs.Empty);

    /// <summary>Whether the pane is the active one in its dock group.</summary>
    [ObservableProperty]
    private bool _isActive;

    /// <summary>
    /// Placeholder text shown while a pane has no real content.
    /// </summary>
    /// <remarks>
    /// Stage 5.1 §12 requires an empty state to state a FACT rather than look broken, and
    /// never to be simply blank. Task 2 builds only the shell, so every pane is empty by
    /// design - saying so is more honest than an unexplained void.
    /// </remarks>
    public abstract string EmptyStateMessage { get; }

    /// <inheritdoc />
    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }

        _disposed = true;
        Dispose(disposing: true);
        GC.SuppressFinalize(this);
    }

    /// <summary>Releases pane-specific resources and event subscriptions.</summary>
    /// <param name="disposing">True when called from <see cref="Dispose()"/>.</param>
    protected virtual void Dispose(bool disposing)
    {
    }
}
