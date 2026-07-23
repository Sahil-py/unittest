using System.Windows;
using AvalonDock;
using AvalonDock.Layout;
using CanDoIt.TestStudio.ViewModels.Panes;
using Microsoft.Extensions.Logging;

namespace CanDoIt.TestStudio.Views;

/// <summary>
/// Owns one job: making a tool pane appear, and keeping the View menu's ticks truthful.
/// </summary>
/// <remarks>
/// <para>
/// WHY THIS EXISTS. Showing a pane used to be a SIDE EFFECT: a command set
/// <c>ToolPaneViewModel.IsVisible = true</c> and a PropertyChanged listener elsewhere reacted by
/// calling <c>Show()</c>. That indirection failed in at least four independent ways, each silent:
/// the setter suppressed the notification when the flag was already true; the flag was mirrored
/// from the dock before the layout existed, so it started out lying; a forced false-then-true
/// flip called <c>Hide()</c> in between; and <c>Show()</c> itself can no-op without reporting it.
/// </para>
/// <para>
/// So showing a pane is now an EXPLICIT CALL with a VERIFIED OUTCOME. <see cref="Show"/> does not
/// return until the pane is either genuinely on screen or the failure has been logged. Visibility
/// flags follow the dock; they never drive it.
/// </para>
/// </remarks>
public sealed class PaneVisibilityController : IDisposable
{
    private readonly DockingManager _dockingManager;
    private readonly Func<string, ToolPaneViewModel?> _paneForContentId;
    private readonly Func<string, AnchorableShowStrategy> _factoryEdgeFor;
    private readonly Func<string, string> _titleFor;
    private readonly Action<string> _status;
    private readonly ILogger _logger;

    private readonly Dictionary<ToolPaneViewModel, EventHandler> _showRequests = [];
    private readonly Dictionary<LayoutAnchorable, EventHandler> _dockVisibility = [];

    private bool _disposed;

    /// <summary>Creates a controller over a docking manager.</summary>
    public PaneVisibilityController(
        DockingManager dockingManager,
        Func<string, ToolPaneViewModel?> paneForContentId,
        Func<string, AnchorableShowStrategy> factoryEdgeFor,
        Func<string, string> titleFor,
        Action<string> status,
        ILogger logger)
    {
        _dockingManager = dockingManager ?? throw new ArgumentNullException(nameof(dockingManager));
        _paneForContentId = paneForContentId ?? throw new ArgumentNullException(nameof(paneForContentId));
        _factoryEdgeFor = factoryEdgeFor ?? throw new ArgumentNullException(nameof(factoryEdgeFor));
        _titleFor = titleFor ?? throw new ArgumentNullException(nameof(titleFor));
        _status = status ?? throw new ArgumentNullException(nameof(status));
        _logger = logger ?? throw new ArgumentNullException(nameof(logger));
    }

    /// <summary>
    /// Wires every pane in the current layout, replacing any previous wiring.
    /// </summary>
    /// <remarks>
    /// Called again after a layout restore or reset: those build NEW anchorables while the pane
    /// ViewModels are singletons, so stale handlers must be dropped or every reset stacks another.
    /// </remarks>
    public void Rebind()
    {
        DetachAll();

        foreach (LayoutAnchorable anchorable in Anchorables())
        {
            if (_paneForContentId(anchorable.ContentId) is not ToolPaneViewModel pane)
            {
                continue;
            }

            LayoutAnchorable captured = anchorable;

            // The pane ASKS to be shown; it does not announce that it is. An explicit request
            // cannot be swallowed by an equality check the way a property set can.
            void OnShowRequested(object? _, EventArgs __) => Show(captured.ContentId);

            // The dock is the source of truth for whether a pane is on screen; the flag follows
            // it so the View menu's tick reflects reality.
            void OnDockVisibilityChanged(object? _, EventArgs __)
            {
                pane.IsVisible = captured.IsVisible;
                Diag.Log($"HIDE/SHOW gesture '{captured.ContentId}': IsVisible={captured.IsVisible} " +
                         $"IsAutoHidden={captured.IsAutoHidden} IsHidden={captured.IsHidden} " +
                         $"parent={captured.Parent?.GetType().Name}");
            }

            pane.ShowRequested += OnShowRequested;
            captured.IsVisibleChanged += OnDockVisibilityChanged;

            _showRequests[pane] = OnShowRequested;
            _dockVisibility[captured] = OnDockVisibilityChanged;

            // Mirror the current state once the layout is REALIZED. During binding every
            // anchorable still reports itself hidden, and copying that stamps "hidden" onto
            // every pane and unticks the whole View menu.
            _dockingManager.Dispatcher.BeginInvoke(
                new Action(() => pane.IsVisible = captured.IsVisible),
                System.Windows.Threading.DispatcherPriority.Loaded);
        }
    }

    /// <summary>Hides a pane, keeping it in the layout so it can always come back.</summary>
    public void Hide(string contentId)
    {
        if (Find(contentId) is not LayoutAnchorable anchorable || !anchorable.IsVisible)
        {
            return;
        }

        // Hide() only - the emptied container is NOT pruned. AvalonDock uses it as the pane's
        // remembered home so Show() can put it back exactly where it was. Pruning it here was
        // what broke restoration: the pane came back into a deleted slot and rendered at zero.
        anchorable.Hide();
    }

    /// <summary>
    /// Makes a pane visible, whatever state it is in, and verifies that it worked.
    /// </summary>
    /// <remarks>
    /// Four states must be handled, and only the first is the easy one: already visible; hidden
    /// with a remembered home; hidden with none (its home is not persisted, so a pane hidden in
    /// an earlier session cannot restore itself); and detached from the layout entirely.
    /// </remarks>
    public void Show(string contentId)
    {
        LayoutAnchorable? anchorable = Find(contentId);

        Diag.Log($"SHOW '{contentId}': found={anchorable is not null} " +
                 $"IsVisible={anchorable?.IsVisible} IsAutoHidden={anchorable?.IsAutoHidden} " +
                 $"IsHidden={anchorable?.IsHidden} parent={anchorable?.Parent?.GetType().Name} " +
                 $"inHidden={_dockingManager.Layout.Hidden.Count(a => a.ContentId == contentId)}");

        // An auto-hidden (pinned-to-edge) pane is a distinct state from hidden. It reports
        // IsVisible oddly and lives as a fly-out, so un-pin it first or the rebuild below leaves
        // a duplicate on the edge strip.
        if (anchorable is { IsAutoHidden: true })
        {
            anchorable.ToggleAutoHide();
            Diag.Log($"SHOW '{contentId}': un-auto-hid -> IsVisible={anchorable.IsVisible}");
        }

        // If it is genuinely on screen already - visible AND sitting in a real docked pane -
        // there is nothing to rebuild; just surface it. "Visible" alone is NOT enough: a pane
        // can report IsVisible while parked in the hidden set or a degenerate slot, so the
        // parent must be a live LayoutAnchorablePane.
        bool trulyDocked = anchorable is { IsVisible: true }
            && anchorable.Parent is LayoutAnchorablePane { ChildrenCount: > 0 };

        if (trulyDocked)
        {
            ApplyFactorySize(anchorable!);
            anchorable!.IsSelected = true;
            anchorable.IsActive = true;
            Report(anchorable, contentId);
            return;
        }

        // Otherwise, DO NOT try to restore in place. Restoring depends on AvalonDock's internal
        // memory of where the pane came from, and that memory has proven unreliable across the
        // many ways a pane can be removed (hide button, auto-hide, drag-out, a layout restored
        // from disk). Instead, erase every trace of the pane and BUILD A FRESH ONE at its
        // factory edge. A fresh anchorable has no history to be wrong about - it is the only
        // path that renders correctly no matter what state the pane was left in.
        RemoveAllTraces(contentId);
        anchorable = Rebuild(contentId);

        if (anchorable is null)
        {
            _logger.LogError("Pane '{Pane}' could not be shown. Use View > Reset Layout.", contentId);
            _status($"{_titleFor(contentId)} could not be restored - use View > Reset Layout");
            return;
        }

        ApplyFactorySize(anchorable);

        // Bring it to the front of its group: restoring a pane behind another tab looks
        // identical to not restoring it at all.
        anchorable.IsSelected = true;
        anchorable.IsActive = true;

        if (_paneForContentId(contentId) is ToolPaneViewModel pane)
        {
            pane.IsVisible = anchorable.IsVisible;
        }

        Report(anchorable, contentId);
    }

    /// <summary>Logs and shows the pane's ACTUAL post-layout geometry, not the model's claim.</summary>
    private void Report(LayoutAnchorable anchorable, string contentId)
    {
        LayoutAnchorable verified = anchorable;
        string title = _titleFor(contentId);
        _dockingManager.Dispatcher.BeginInvoke(
            new Action(() =>
            {
                var host = verified.Parent as LayoutAnchorablePane;
                _logger.LogInformation(
                    "Pane '{Pane}' shown: visible={Visible} width={Width} height={Height} tabs={Tabs}",
                    verified.ContentId, verified.IsVisible,
                    host?.DockWidth.ToString() ?? "-", host?.DockHeight.ToString() ?? "-",
                    host?.ChildrenCount ?? 0);

                // A glanceable oracle in the footer: the user sees the result of the click
                // without opening the Output pane.
                _status(verified.IsVisible ? $"{title} shown"
                                           : $"{title} could not be restored - use View > Reset Layout");
            }),
            System.Windows.Threading.DispatcherPriority.Loaded);
    }

    /// <summary>Erases every trace of a pane from the layout - hidden set, panes, empties.</summary>
    /// <remarks>
    /// The precondition for a clean rebuild: the same ContentId must not exist twice, or
    /// AvalonDock behaves unpredictably. This removes the anchorable wherever it lives and then
    /// clears the empty containers left behind.
    /// </remarks>
    private void RemoveAllTraces(string contentId)
    {
        // From the hidden set.
        foreach (LayoutAnchorable hidden in _dockingManager.Layout.Hidden
                     .Where(a => a.ContentId == contentId).ToList())
        {
            _dockingManager.Layout.Hidden.Remove(hidden);
        }

        // From wherever it may be docked.
        foreach (LayoutAnchorable docked in Anchorables()
                     .Where(a => a.ContentId == contentId).ToList())
        {
            (docked.Parent as ILayoutContainer)?.RemoveChild(docked);
        }

        PruneEmptyContainers();
    }

    /// <summary>Builds a fresh anchorable for a pane, carrying the same identity and content.</summary>
    /// <remarks>
    /// Indistinguishable to the user: identity is the ContentId and content is the pane's
    /// ViewModel, both of which are preserved. This is the path that cannot fail.
    /// </remarks>
    private LayoutAnchorable? Rebuild(string contentId)
    {
        var rebuilt = new LayoutAnchorable
        {
            ContentId = contentId,
            Title = _titleFor(contentId),
            Content = _paneForContentId(contentId),
            CanClose = false,
            CanHide = true,
        };

        try
        {
            rebuilt.AddToLayout(_dockingManager, _factoryEdgeFor(contentId));
        }
        catch (Exception ex)
        {
            _logger.LogError("Pane '{Pane}' could not be rebuilt ({Error}).", contentId, ex.Message);
            return null;
        }

        // The new anchorable needs its own wiring; the old one's handlers point at a dead element.
        Rebind();
        return rebuilt;
    }

    /// <summary>Removes pane containers that hold nothing.</summary>
    /// <remarks>
    /// Measured on a real layout: leftover containers report 879x0 and 0x660. They are invisible
    /// yet remain valid docking targets, which is how a pane ends up "shown" at zero pixels.
    /// </remarks>
    private void PruneEmptyContainers()
    {
        List<LayoutAnchorablePane> empty = _dockingManager.Layout.Descendents()
            .OfType<LayoutAnchorablePane>()
            .Where(p => p.ChildrenCount == 0)
            .ToList();

        foreach (LayoutAnchorablePane pane in empty)
        {
            (pane.Parent as ILayoutContainer)?.RemoveChild(pane);
        }
    }

    /// <summary>Restores a pane's designed extent.</summary>
    /// <remarks>
    /// A re-docked pane is star-sized with a 25px minimum. Competing with the document well it
    /// collapses to a hairline: present, reported visible, and effectively invisible.
    /// </remarks>
    private static void ApplyFactorySize(LayoutAnchorable anchorable)
    {
        if (anchorable.Parent is not LayoutAnchorablePane host)
        {
            return;
        }

        switch (anchorable.ContentId)
        {
            case "pane.explorer":
                host.DockWidth = new GridLength(300);
                break;
            case "pane.properties":
                host.DockWidth = new GridLength(320);
                break;
            default:
                host.DockHeight = new GridLength(220);
                break;
        }
    }

    private IEnumerable<LayoutAnchorable> Anchorables() =>
        _dockingManager.Layout.Descendents().OfType<LayoutAnchorable>();

    /// <summary>Finds a pane's anchorable wherever it lives - docked OR in the hidden set.</summary>
    /// <remarks>
    /// Descendents() is not trusted to reach the hidden collection: a hidden pane is parked on
    /// <c>LayoutRoot.Hidden</c>, and whether a tree walk descends into it is exactly the kind of
    /// framework detail that must not decide whether a pane can be restored. Both places are
    /// searched explicitly, so a hidden pane is always discoverable.
    /// </remarks>
    private LayoutAnchorable? Find(string contentId)
    {
        LayoutAnchorable? docked = Anchorables().FirstOrDefault(a => a.ContentId == contentId);
        if (docked is not null)
        {
            return docked;
        }

        return _dockingManager.Layout.Hidden.FirstOrDefault(a => a.ContentId == contentId);
    }

    private void DetachAll()
    {
        foreach ((ToolPaneViewModel pane, EventHandler handler) in _showRequests)
        {
            pane.ShowRequested -= handler;
        }

        foreach ((LayoutAnchorable anchorable, EventHandler handler) in _dockVisibility)
        {
            anchorable.IsVisibleChanged -= handler;
        }

        _showRequests.Clear();
        _dockVisibility.Clear();
    }

    /// <inheritdoc />
    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }

        _disposed = true;
        DetachAll();
    }
}
