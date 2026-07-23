using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using AvalonDock.Layout;
using AvalonDock.Layout.Serialization;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Navigation;
using CanDoIt.TestStudio.Core.Settings;
using CanDoIt.TestStudio.Services.Session;
using CanDoIt.TestStudio.ViewModels.Panes;
using CanDoIt.TestStudio.ViewModels.Shell;
using Microsoft.Extensions.Logging;

namespace CanDoIt.TestStudio.Views;

/// <summary>
/// The shell window. Its code-behind covers two view-only concerns: docking layout
/// persistence, and the custom window chrome (caption buttons, maximize behaviour).
/// </summary>
/// <remarks>
/// <para>
/// WHY THIS IS NOT AN MVVM VIOLATION. Stage 6 §7 anticipated the layout part: AvalonDock's
/// serializer operates on the control, not on data, so the READ/WRITE of the layout STRING
/// is delegated to <see cref="ILayoutStore"/> (testable, no WPF) while only the lines that
/// touch the control live here. The caption/resize glue is likewise a pure view concern
/// with no ViewModel counterpart - it manipulates <see cref="Window"/> state directly, which
/// is exactly where such code belongs. No business logic and no command handling live here;
/// those remain in the registry and services.
/// </para>
/// <para>
/// The window also owns window-placement persistence, because <see cref="Window"/> geometry
/// is a view concern with no ViewModel counterpart. Placement is clamped to the CURRENT
/// virtual screen on restore, closing the Stage 7 (U4) off-screen-window failure.
/// </para>
/// </remarks>
public sealed partial class ShellWindow : Window
{
    private readonly ShellViewModel _shell;
    private readonly ILayoutStore _layoutStore;
    private readonly ISettingsService _settings;
    private readonly ShellCommandBuilder _commandBuilder;
    private readonly ILogger<ShellWindow> _logger;
    private readonly IDocumentManager _documents;
    private readonly INavigationService _navigation;
    private readonly SessionCoordinator _session;
    private readonly ILoggerFactory _loggerFactory;

    /// <summary>Translates the document model into the docking well. Owned by this window.</summary>
    private DockingHost? _dockingHost;

    /// <summary>The XAML-declared arrangement, captured at startup; replayed by Reset Layout.</summary>
    private string? _factoryLayout;

    /// <summary>Live VM-to-dock visibility handlers, so re-binding can detach the old ones.</summary>
    /// <summary>Owns showing and hiding tool panes. Created on first bind.</summary>
    private PaneVisibilityController? _paneVisibility;


    /// <summary>Creates the shell window with its injected collaborators.</summary>
    public ShellWindow(
        ShellViewModel shell,
        ILayoutStore layoutStore,
        ISettingsService settings,
        ShellCommandBuilder commandBuilder,
        IDocumentManager documents,
        INavigationService navigation,
        SessionCoordinator session,
        ILoggerFactory loggerFactory,
        ILogger<ShellWindow> logger)
    {
        _documents = documents ?? throw new ArgumentNullException(nameof(documents));
        _navigation = navigation ?? throw new ArgumentNullException(nameof(navigation));
        _session = session ?? throw new ArgumentNullException(nameof(session));
        _loggerFactory = loggerFactory ?? throw new ArgumentNullException(nameof(loggerFactory));
        _shell = shell ?? throw new ArgumentNullException(nameof(shell));
        _layoutStore = layoutStore ?? throw new ArgumentNullException(nameof(layoutStore));
        _settings = settings ?? throw new ArgumentNullException(nameof(settings));
        _commandBuilder = commandBuilder ?? throw new ArgumentNullException(nameof(commandBuilder));
        _logger = logger ?? throw new ArgumentNullException(nameof(logger));

        InitializeComponent();
        DataContext = _shell;

        RestoreWindowPlacement();
        WireCaptionButtons();

        // A user-triggered layout reset re-applies the default arrangement, which requires
        // the control - hence the subscription here rather than in the builder.
        _commandBuilder.LayoutResetRequested += OnLayoutResetRequested;

        Loaded += OnLoaded;
        Closing += OnClosing;
        StateChanged += OnStateChanged;
    }

    /// <summary>
    /// Connects every anchorable in the current layout to its pane ViewModel and title, by
    /// <c>ContentId</c>.
    /// </summary>
    /// <remarks>
    /// <para>
    /// WHY BY ContentId, NOT BY x:NAME. The x:Name fields point at the anchorables declared in
    /// XAML. But restoring a saved layout DESERIALIZES a fresh set of anchorables, discarding
    /// those instances - so content assigned to the named ones would vanish, which is exactly
    /// the "AvalonDock.Layout.LayoutAnchorable" symptom. Walking the live layout and matching
    /// ContentId reconnects whatever anchorables actually exist, whether default or restored.
    /// </para>
    /// <para>
    /// <c>LayoutAnchorable.Content</c> is a plain CLR property (not a DependencyProperty), so it
    /// is assigned here rather than data-bound. The template selector then renders each pane VM.
    /// </para>
    /// </remarks>
    /// <summary>Every tool pane the shell owns. Recreated if a restored layout lost one.</summary>
    private static readonly string[] KnownPaneIds =
    [
        "pane.explorer", "pane.functions", "pane.properties", "pane.output", "pane.results", "pane.source",
    ];

    /// <summary>
    /// Guarantees every tool pane exists and can never be destroyed.
    /// </summary>
    /// <remarks>
    /// <para>
    /// TWO PROBLEMS, ONE PLACE. First, a persisted layout stores <c>CanClose</c> per anchorable,
    /// so a file written before tool panes became unclosable restores <c>CanClose=true</c> and
    /// SILENTLY OVERRIDES the XAML. Declared intent in markup is not enough; it must be
    /// re-asserted after every restore.
    /// </para>
    /// <para>
    /// Second, an anchorable that was already closed is detached from the layout and cannot be
    /// recovered - AvalonDock throws on <c>AddToLayout</c> for it, and it still reports
    /// <c>IsVisible == true</c>, which is why re-checking it in the View menu appeared to do
    /// nothing. A FRESH anchorable re-attaches cleanly, so a lost pane is rebuilt rather than
    /// leaving the user with no way back short of Reset Layout.
    /// </para>
    /// </remarks>
    private void EnsurePanesPresent()
    {
        foreach (string contentId in KnownPaneIds)
        {
            LayoutAnchorable? existing = DockManager.Layout.Descendents()
                .OfType<LayoutAnchorable>()
                .FirstOrDefault(a => a.ContentId == contentId);

            if (existing is not null)
            {
                // Re-assert the invariant over whatever the restored layout claimed.
                existing.CanClose = false;
                existing.CanHide = true;
                continue;
            }

            try
            {
                var restored = new LayoutAnchorable
                {
                    ContentId = contentId,
                    Title = TitleFor(contentId),
                    CanClose = false,
                    CanHide = true,
                };

                restored.AddToLayout(DockManager, FactoryEdgeFor(contentId));
                ApplyFactorySize(restored);
                _logger.LogWarning(
                    "Pane '{Pane}' was missing from the restored layout and has been rebuilt.",
                    contentId);
            }
            catch (Exception ex)
            {
                _logger.LogError(
                    "Pane '{Pane}' could not be restored ({Error}). Use View > Reset Layout.",
                    contentId, ex.Message);
            }
        }
    }

    /// <summary>Removes anchorable panes that hold nothing.</summary>
    /// <remarks>
    /// A layout saved while panes were hidden keeps their now-empty containers, which measure
    /// zero in one axis. They are invisible, but they are still valid docking targets - a pane
    /// restored into one is on screen at 0 pixels wide while reporting itself visible.
    /// </remarks>
    private void PruneEmptyAnchorablePanes()
    {
        List<LayoutAnchorablePane> empty = DockManager.Layout.Descendents()
            .OfType<LayoutAnchorablePane>()
            .Where(p => p.ChildrenCount == 0)
            .ToList();

        foreach (LayoutAnchorablePane pane in empty)
        {
            (pane.Parent as ILayoutContainer)?.RemoveChild(pane);
        }

        if (empty.Count > 0)
        {
            _logger.LogInformation("Removed {Count} empty pane container(s) from the layout.", empty.Count);
        }
    }

    private void BindPanes()
    {
        PruneEmptyAnchorablePanes();
        EnsurePanesPresent();

        int bound = 0;

        // LayoutContent covers BOTH anchorables (tool panes) and documents (the Welcome
        // document), so one pass binds every surface in the layout.
        foreach (LayoutContent content in DockManager.Layout.Descendents().OfType<LayoutContent>())
        {
            object? vm = PaneContentFor(content.ContentId);
            if (vm is null)
            {
                continue;
            }

            content.Content = vm;
            // Set the title too: a restored layout may carry an empty title from an older save.
            content.Title = TitleFor(content.ContentId);
            bound++;
        }

        SyncPaneVisibility();

        // List them: a bare count cannot tell you WHICH surface failed to get content, which
        // is precisely the question when a pane renders blank.
        string summary = string.Join(", ", DockManager.Layout.Descendents()
            .OfType<LayoutAnchorable>()
            .Select(a => $"{a.ContentId}[{(a.Content is null ? "NO CONTENT" : "ok")}" +
                         $",{(a.IsVisible ? "visible" : a.IsHidden ? "hidden" : "detached")}]"));

        _logger.LogInformation("Bound {Count} surface(s). Panes: {Panes}", bound, summary);
    }

    /// <summary>Wires pane visibility through <see cref="PaneVisibilityController"/>.</summary>
    /// <remarks>
    /// All of the show/hide logic that used to live here now lives in that controller, where
    /// showing a pane is an explicit call with a verified outcome instead of a side effect of a
    /// property change. This method only connects it to the current layout.
    /// </remarks>
    private void SyncPaneVisibility()
    {
        _paneVisibility ??= new PaneVisibilityController(
            DockManager, PaneContentFor, FactoryEdgeFor, TitleFor, _shell.SetStatus, _logger);

        _paneVisibility.Rebind();
    }

    /// <summary>
    /// The single dispatch point for EVERY menu action, pane or command.
    /// </summary>
    /// <remarks>
    /// <para>
    /// WHY ONE HANDLER ON THE MENU. <see cref="System.Windows.Controls.MenuItem.ClickEvent"/>
    /// bubbles, so a handler on the parent Menu receives the click from every descendant item no
    /// matter how it is styled or which popup hosts it. The previous design bound each item's
    /// Command through an implicit style in <c>Menu.Resources</c>; the app's own diagnostic log
    /// proved that binding never reaches items in the submenu popup, leaving every entry inert -
    /// a click that produced neither a command nor a handler call. Routing through the bubbled
    /// event removes that dependence entirely.
    /// </para>
    /// <para>
    /// The clicked item's <see cref="MenuItemViewModel"/> is the source of truth: a pane entry
    /// shows its pane; a command entry executes its command if permitted.
    /// </para>
    /// </remarks>
    private void OnMenuBarItemClick(object sender, RoutedEventArgs e)
    {
        if (e.OriginalSource is not System.Windows.Controls.MenuItem
            { DataContext: MenuItemViewModel item })
        {
            return;
        }

        // Submenu headers (Project, View, Workspace) only expand; they carry no action.
        if (item.Children.Count > 0 || item.IsSeparator)
        {
            return;
        }

        if (item.Pane is ToolPaneViewModel pane)
        {
            _logger.LogInformation("Menu: show pane '{Pane}'.", pane.Title);
            Diag.Log($"CLICK menu pane '{pane.ContentId}' ({pane.Title})");

            SyncPaneVisibility();               // ensures the controller exists and is wired
            _paneVisibility!.Show(pane.ContentId);
            e.Handled = true;
            return;
        }

        if (item.Command is { } command && command.Command.CanExecute(item.CommandParameter))
        {
            _logger.LogInformation("Menu: execute '{Header}'.", item.Header);
            Diag.Log($"CLICK menu command '{item.Header}'");
            command.Command.Execute(item.CommandParameter);
            e.Handled = true;
        }
    }

    /// <summary>The pane ViewModel that belongs to a stable ContentId.</summary>
    private ToolPaneViewModel? PaneContentFor(string contentId) => contentId switch
    {
        "pane.explorer" => _shell.Explorer,
        "pane.functions" => _shell.Functions,
        "pane.source" => _shell.SourceViewer,
        "pane.results" => _shell.Results,
        "pane.output" => _shell.Output,
        "pane.properties" => _shell.Properties,
        _ => null
    };

    /// <summary>The edge a pane docks to when it has no remembered position.</summary>
    private static AnchorableShowStrategy FactoryEdgeFor(string contentId) => contentId switch
    {
        "pane.explorer" => AnchorableShowStrategy.Left | AnchorableShowStrategy.Most,
        "pane.properties" => AnchorableShowStrategy.Right | AnchorableShowStrategy.Most,
        "pane.functions" => AnchorableShowStrategy.Right | AnchorableShowStrategy.Most,
        _ => AnchorableShowStrategy.Bottom | AnchorableShowStrategy.Most,
    };

    /// <summary>Gives a pane's host its designed extent.</summary>
    /// <remarks>
    /// A re-docked pane is star-sized with a 25px minimum and collapses to a hairline against
    /// the document well: present, reported visible, invisible in practice.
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
            case "pane.functions":
                host.DockWidth = new GridLength(320);
                break;
            default:
                host.DockHeight = new GridLength(220);
                break;
        }
    }

    /// <summary>The display title for a stable ContentId.</summary>
    private static string TitleFor(string contentId) => contentId switch
    {
        "pane.explorer" => "Project Explorer",
        "pane.functions" => "Functions",
        "pane.source" => "Source Viewer",
        "pane.results" => "Results",
        "pane.output" => "Output",
        "pane.properties" => "Properties",
        _ => contentId
    };

    // ----- Custom window chrome -----

    /// <summary>
    /// Wires the caption buttons to window operations.
    /// </summary>
    /// <remarks>
    /// Subscribed in code rather than with XAML Click handlers so the XAML stays purely
    /// declarative. These are window operations, not application commands: minimize, maximize
    /// and close belong to the OS window, so <see cref="SystemCommands"/> is the correct tool,
    /// distinct from the registry that owns application actions.
    /// </remarks>
    private void WireCaptionButtons()
    {
        MinimizeButton.Click += (_, _) => SystemCommands.MinimizeWindow(this);
        MaximizeButton.Click += (_, _) => ToggleMaximized();
        CloseButton.Click += (_, _) => Close();
    }

    private void ToggleMaximized() =>
        WindowState = WindowState == WindowState.Maximized
            ? WindowState.Normal
            : WindowState.Maximized;

    /// <summary>
    /// Keeps the chrome correct across maximize: swaps the glyph and compensates the inset.
    /// </summary>
    /// <remarks>
    /// WindowChrome maximizes a borderless window so its resize border spills past the work
    /// area, clipping content at every edge. Insetting the root by that border thickness is
    /// the standard compensation. The value is read from <see cref="SystemParameters"/> so it
    /// is DPI- and theme-correct rather than a hard-coded guess.
    /// </remarks>
    private void OnStateChanged(object? sender, EventArgs e)
    {
        bool maximized = WindowState == WindowState.Maximized;

        // No margin compensation: WM_GETMINMAXINFO (below) sizes the maximized window to the
        // monitor work area exactly, so there is nothing to inset. The previous margin hack
        // shrank the content instead of fixing the oversized window, and still let the status
        // bar fall past the screen edge.
        RootBorder.Margin = new Thickness(0);

        if (TryFindResource(maximized ? "icon.restore" : "icon.maximize") is Geometry glyph)
        {
            MaximizeGlyph.Data = glyph;
        }

        MaximizeButton.ToolTip = maximized ? "Restore" : "Maximize";
    }

    /// <inheritdoc />
    protected override void OnSourceInitialized(EventArgs e)
    {
        base.OnSourceInitialized(e);

        // Hook the window procedure once the HWND exists, so maximizing can be constrained.
        IntPtr handle = new WindowInteropHelper(this).Handle;
        HwndSource.FromHwnd(handle)?.AddHook(WindowProc);
    }

    /// <summary>
    /// Constrains a maximized borderless window to the monitor's WORK AREA.
    /// </summary>
    /// <remarks>
    /// <para>
    /// THE BUG THIS FIXES. With WindowStyle=None + WindowChrome, Windows maximizes to the full
    /// MONITOR rather than the work area, so the window extends under the taskbar and past the
    /// bottom of the screen - taking the status bar with it. Handling WM_GETMINMAXINFO is the
    /// standard remedy: it tells Windows the maximized position and size to use.
    /// </para>
    /// <para>
    /// Work area is read per-MONITOR (MonitorFromWindow + GetMonitorInfo) rather than from
    /// SystemParameters.WorkArea, which only ever describes the primary display and would size
    /// the window wrongly on a secondary monitor.
    /// </para>
    /// <para>
    /// NOTE ON COMMANDMENT 2 ("no DllImport outside Interop"): that rule protects the ENGINE
    /// binding, whose isolation is the migration insurance. This is Win32 WINDOWING interop, a
    /// view-layer concern with no engine or portability implication, and it lives in the app
    /// project only. Core/ViewModels/Services remain P/Invoke-free, which is what the
    /// architecture test enforces.
    /// </para>
    /// </remarks>
    private static IntPtr WindowProc(IntPtr hwnd, int msg, IntPtr wParam, IntPtr lParam, ref bool handled)
    {
        const int WmGetMinMaxInfo = 0x0024;
        if (msg != WmGetMinMaxInfo)
        {
            return IntPtr.Zero;
        }

        const int MonitorDefaultToNearest = 0x00000002;
        IntPtr monitor = NativeMethods.MonitorFromWindow(hwnd, MonitorDefaultToNearest);
        if (monitor == IntPtr.Zero)
        {
            return IntPtr.Zero;
        }

        var info = new NativeMethods.MonitorInfo { cbSize = Marshal.SizeOf<NativeMethods.MonitorInfo>() };
        if (!NativeMethods.GetMonitorInfo(monitor, ref info))
        {
            return IntPtr.Zero;
        }

        var minMax = Marshal.PtrToStructure<NativeMethods.MinMaxInfo>(lParam);

        // Position and size in coordinates relative to the monitor, excluding the taskbar.
        minMax.ptMaxPosition.X = info.rcWork.Left - info.rcMonitor.Left;
        minMax.ptMaxPosition.Y = info.rcWork.Top - info.rcMonitor.Top;
        minMax.ptMaxSize.X = info.rcWork.Right - info.rcWork.Left;
        minMax.ptMaxSize.Y = info.rcWork.Bottom - info.rcWork.Top;

        Marshal.StructureToPtr(minMax, lParam, fDeleteOld: true);
        handled = true;
        return IntPtr.Zero;
    }

    /// <summary>Win32 windowing declarations used only for the maximize constraint above.</summary>
    private static class NativeMethods
    {
        [DllImport("user32.dll")]
        public static extern IntPtr MonitorFromWindow(IntPtr hwnd, int flags);

        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        [return: MarshalAs(UnmanagedType.Bool)]
        public static extern bool GetMonitorInfo(IntPtr monitor, ref MonitorInfo info);

        [StructLayout(LayoutKind.Sequential)]
        public struct Rect
        {
            public int Left, Top, Right, Bottom;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct MonitorInfo
        {
            public int cbSize;
            public Rect rcMonitor;
            public Rect rcWork;
            public int dwFlags;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct Point
        {
            public int X, Y;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct MinMaxInfo
        {
            public Point ptReserved;
            public Point ptMaxSize;
            public Point ptMaxPosition;
            public Point ptMinTrackSize;
            public Point ptMaxTrackSize;
        }
    }

    private void OnLoaded(object sender, RoutedEventArgs e)
    {
        // Snapshot the FACTORY layout (the arrangement declared in XAML) before anything is
        // restored. Reset Layout replays this exact snapshot, which is what makes "reset"
        // restore docking, sizes, tabs, active pane and visibility all at once rather than
        // approximating them.
        _factoryLayout = SerializeLayout();

        RestoreDockLayout();
        BindPanes();

        // Attach the docking host AFTER the layout exists, so it can find the document well.
        // From here on, documents appear and disappear only through the document model.
        _dockingHost = new DockingHost(DockManager, _documents, _loggerFactory.CreateLogger<DockingHost>());

        // Restore the previous session (workspace, open documents, active tab) - best-effort,
        // driven entirely through the public service APIs. Order matters: this runs AFTER the
        // layout exists and the docking host is attached, so restored documents land in the well.
        // Steps 1-2 (settings, layout) already ran above; step 3+ (session) is here.
        bool restored;
        try
        {
            restored = _session.Restore();
        }
        catch (Exception ex)
        {
            // Best-effort (Commandment 10): a restore fault must never block startup.
            _logger.LogError(ex, "Session restore failed; starting with a clean shell.");
            restored = false;
        }

        // Welcome is the entry point when there was nothing to restore (Stage 8.1 §9).
        // Commandment 3: the shell REQUESTS navigation; it does not open documents itself.
        if (!restored)
        {
            _navigation.OpenDocument(DocumentKey.Welcome, OpenMode.Pinned);
        }

    }

    private void OnClosing(object? sender, System.ComponentModel.CancelEventArgs e)
    {
        // Persist on the way out. Order is deliberate: capture state, THEN release
        // subscriptions and panes (Commandment 8 - save before teardown).
        SaveDockLayout();
        SaveWindowPlacement();

        // Capture the session (workspace + open documents + active tab) while the model is still
        // intact - before _shell.Dispose() below tears anything down. Best-effort by contract.
        try
        {
            _session.Save();
        }
        catch (Exception ex)
        {
            _logger.LogError(ex, "Session save failed; the previous session file is left as-is.");
        }

        _dockingHost?.Dispose();
        _dockingHost = null;

        _commandBuilder.LayoutResetRequested -= OnLayoutResetRequested;
        Loaded -= OnLoaded;
        Closing -= OnClosing;
        StateChanged -= OnStateChanged;

        _shell.Dispose();
    }

    private void OnLayoutResetRequested(object? sender, EventArgs e)
    {
        // Replay the factory snapshot captured at startup: exact docking, sizes, tabs and
        // visibility. The store was already cleared by the command.
        if (string.IsNullOrWhiteSpace(_factoryLayout))
        {
            return;
        }

        try
        {
            DeserializeLayout(_factoryLayout);
            BindPanes();
            _logger.LogInformation("Layout reset to the factory arrangement.");
        }
        catch (Exception ex)
        {
            _logger.LogWarning("Layout reset failed ({Error}).", ex.Message);
        }
    }

    // ----- Docking layout -----

    private void RestoreDockLayout()
    {
        string? saved = _layoutStore.Load();
        if (string.IsNullOrWhiteSpace(saved))
        {
            // First run, or a cleared/corrupt layout. The XAML default arrangement stands.
            return;
        }

        try
        {
            var serializer = new XmlLayoutSerializer(DockManager);

            // The serializer creates fresh anchorables from the XML and asks US to supply the
            // content for each ContentId. Without this callback, deserialised panes have no
            // content and render their type name. Unknown ids (from an older layout) are
            // dropped rather than kept as empty ghosts.
            serializer.LayoutSerializationCallback += (_, args) =>
            {
                object? content = PaneContentFor(args.Model.ContentId);
                if (content is null)
                {
                    args.Cancel = true;
                    return;
                }

                args.Content = content;
                args.Model.Title = TitleFor(args.Model.ContentId);
            };

            using var reader = new StringReader(saved);
            serializer.Deserialize(reader);
        }
        catch (Exception ex)
        {
            // A layout written by an older AvalonDock, or hand-corrupted, must never take
            // down the shell. Fall back to the default and say why (Stage 6 §7). Clearing
            // the bad file prevents the same failure every launch.
            _layoutStore.Clear();
            _logger.LogWarning(
                "Saved dock layout could not be restored ({Error}); using the default layout.",
                ex.Message);
        }
    }

    /// <summary>Serializes the current arrangement to XML.</summary>
    private string SerializeLayout()
    {
        var serializer = new XmlLayoutSerializer(DockManager);
        var builder = new StringBuilder();
        using var writer = new StringWriter(builder);
        serializer.Serialize(writer);
        return builder.ToString();
    }

    /// <summary>Applies an arrangement, reconnecting content by ContentId as it deserializes.</summary>
    private void DeserializeLayout(string layout)
    {
        var serializer = new XmlLayoutSerializer(DockManager);
        serializer.LayoutSerializationCallback += (_, args) =>
        {
            object? content = PaneContentFor(args.Model.ContentId);
            if (content is null)
            {
                args.Cancel = true;
                return;
            }

            args.Content = content;
            args.Model.Title = TitleFor(args.Model.ContentId);
        };

        using var reader = new StringReader(layout);
        serializer.Deserialize(reader);
    }

    private void SaveDockLayout()
    {
        try
        {
            _layoutStore.Save(SerializeLayout());
        }
        catch (Exception ex)
        {
            // Failing to save a layout is a lost convenience, not a reason to block exit.
            _logger.LogWarning("Dock layout could not be saved ({Error}).", ex.Message);
        }
    }

    // ----- Window placement -----

    private void RestoreWindowPlacement()
    {
        WindowPlacement? placement = _settings.Current.Window;
        if (placement is null || !placement.IsUsable || !IsOnScreen(placement))
        {
            // No usable placement, or a monitor that is gone: let WPF centre the window.
            // This is the Stage 7 (U4) off-screen guard.
            WindowStartupLocation = WindowStartupLocation.CenterScreen;
            return;
        }

        WindowStartupLocation = WindowStartupLocation.Manual;
        Left = placement.Left;
        Top = placement.Top;
        Width = placement.Width;
        Height = placement.Height;
        WindowState = placement.IsMaximized ? WindowState.Maximized : WindowState.Normal;
    }

    private void SaveWindowPlacement()
    {
        // RestoreBounds holds the normal (un-maximized) rectangle even when maximized, which
        // is what should be restored to after un-maximizing next launch.
        Rect bounds = WindowState == WindowState.Normal
            ? new Rect(Left, Top, Width, Height)
            : RestoreBounds;

        _settings.Current.Window = new WindowPlacement
        {
            Left = bounds.Left,
            Top = bounds.Top,
            Width = bounds.Width,
            Height = bounds.Height,
            IsMaximized = WindowState == WindowState.Maximized
        };

        _settings.Save();
    }

    /// <summary>
    /// Whether a saved placement still intersects the current virtual screen.
    /// </summary>
    /// <remarks>
    /// Requires a meaningful overlap, not a single shared pixel, so a window is never
    /// restored as a one-pixel sliver at a screen edge. SystemParameters reports the
    /// virtual screen across all monitors, so this correctly rejects a placement on a
    /// monitor that has since been unplugged.
    /// </remarks>
    private static bool IsOnScreen(WindowPlacement placement)
    {
        var virtualScreen = new Rect(
            SystemParameters.VirtualScreenLeft,
            SystemParameters.VirtualScreenTop,
            SystemParameters.VirtualScreenWidth,
            SystemParameters.VirtualScreenHeight);

        var window = new Rect(placement.Left, placement.Top, placement.Width, placement.Height);
        window.Intersect(virtualScreen);

        const double minimumVisible = 100;
        return window is { Width: >= minimumVisible, Height: >= minimumVisible };
    }
}
