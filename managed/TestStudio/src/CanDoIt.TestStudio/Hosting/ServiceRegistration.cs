using System.IO;
using System.Windows.Threading;
using CanDoIt.TestStudio.Core;
using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Commands;
using CanDoIt.TestStudio.Core.Diagnostics;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Workspace;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Engine;
using CanDoIt.TestStudio.Core.Navigation;
using CanDoIt.TestStudio.Core.Output;
using CanDoIt.TestStudio.Core.Projects;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Core.Session;
using CanDoIt.TestStudio.Core.Settings;
using CanDoIt.TestStudio.Core.Snapshot;
using CanDoIt.TestStudio.Core.Theming;
using CanDoIt.TestStudio.Core.Threading;
using CanDoIt.TestStudio.Dialogs;
using CanDoIt.TestStudio.Logging;
using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.Services.Abi;
using CanDoIt.TestStudio.Services.Commands;
using CanDoIt.TestStudio.Services.Diagnostics;
using CanDoIt.TestStudio.Services.Documents;
using CanDoIt.TestStudio.Services.Session;
using CanDoIt.TestStudio.Services.Workspace;
using CanDoIt.TestStudio.Services.Navigation;
using CanDoIt.TestStudio.Services.Projects;

using CanDoIt.TestStudio.Services.Settings;
using CanDoIt.TestStudio.Services.Snapshot;
using CanDoIt.TestStudio.Threading;
using CanDoIt.TestStudio.ViewModels.Documents;
using CanDoIt.TestStudio.ViewModels;
using CanDoIt.TestStudio.ViewModels.Panes;
using CanDoIt.TestStudio.ViewModels.Shell;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;

namespace CanDoIt.TestStudio.Hosting;

/// <summary>
/// The composition root: every dependency in the application is registered here and nowhere
/// else.
/// </summary>
/// <remarks>
/// <para>
/// Commandment 6 (Stage 7 §11): no service locator. Registration lives in one place so the
/// object graph is READABLE - a maintainer sees the whole wiring in one file rather than
/// discovering it call-by-call - and so nothing reaches into a static provider to resolve
/// what it should have been given.
/// </para>
/// <para>
/// Grouped per layer (<c>AddCore</c> / <c>AddServices</c> / <c>AddViewModels</c>) as Stage 6
/// §14 prescribes, so the graph stays legible as it grows across phases.
/// </para>
/// </remarks>
internal static class ServiceRegistration
{
    /// <summary>Registers everything the shell needs, given the UI thread's dispatcher.</summary>
    /// <param name="services">The container being built.</param>
    /// <param name="uiDispatcher">
    /// The WPF dispatcher for the UI thread. Passed in rather than resolved because it is a
    /// pre-existing object the host does not own - the container adapts it, it does not
    /// create it.
    /// </param>
    /// <param name="applicationControl">
    /// The application lifetime hook, implemented by <c>App</c>. Passed in for the same
    /// reason: the WPF Application already exists before the container does.
    /// </param>
    /// <param name="themeApplier">
    /// The theme mechanism, which must wrap the live Application and so is created by the
    /// app, not the container.
    /// </param>
    public static void AddTestStudio(
        this IServiceCollection services,
        Dispatcher uiDispatcher,
        IApplicationControl applicationControl,
        IThemeApplier themeApplier)
    {
        ArgumentNullException.ThrowIfNull(services);
        ArgumentNullException.ThrowIfNull(uiDispatcher);
        ArgumentNullException.ThrowIfNull(applicationControl);
        ArgumentNullException.ThrowIfNull(themeApplier);

        // Objects the container did not create but must hand out. Registered as instances
        // so their WPF-bound lifetime stays owned by the app, not the container.
        services.AddSingleton(applicationControl);
        services.AddSingleton(themeApplier);
        services.AddSingleton<IUiDispatcher>(new WpfUiDispatcher(uiDispatcher));

        services.AddCore();
        services.AddServices();
        services.AddViewModels();
        services.AddViews();
    }

    /// <summary>The WPF windows. This is the only registration that references view types.</summary>
    /// <remarks>
    /// Kept in its own method, and last, so the layering reads top-to-bottom: Core, then
    /// behaviour, then presentation state, then the views that render it. The shell is a
    /// singleton - there is exactly one shell window for the process lifetime.
    /// </remarks>
    private static void AddViews(this IServiceCollection services)
    {
        services.AddSingleton<Views.ShellWindow>();
    }

    /// <summary>Cross-cutting primitives with no dependencies of their own.</summary>
    private static void AddCore(this IServiceCollection services)
    {
        // A single stopwatch-backed timeline, shared so every phase marks against the same
        // origin. Registered as the concrete type too, so App can Mark() before the graph
        // is otherwise touched.
        services.AddSingleton<StartupTimeline>();
        services.AddSingleton<IStartupTimeline>(sp => sp.GetRequiredService<StartupTimeline>());
    }

    /// <summary>Behavioural services - implementations of Core contracts.</summary>
    private static void AddServices(this IServiceCollection services)
    {
        string appDataDirectory = ResolveAppDataDirectory();

        services.AddSingleton<ISettingsService>(_ => new SettingsService(appDataDirectory));
        services.AddSingleton<ILayoutStore>(_ => new LayoutStore(appDataDirectory));

        services.AddSingleton<ICommandRegistry, CommandRegistry>();
        services.AddSingleton<IStatusService, StatusService>();

        // NavigationService is registered by both its interface and concrete type: consumers
        // depend on INavigationService, but the shell needs the concrete RegisterSurface to
        // declare which surfaces exist. One instance backs both.
        services.AddSingleton<NavigationService>();
        services.AddSingleton<INavigationService>(sp => sp.GetRequiredService<NavigationService>());

        // --- Phase 2: project loading & selection ---
        services.AddSingleton<ISelectionContext, SelectionContext>();
        services.AddSingleton<IFileDialogService, WpfFileDialogService>();

        // --- M3: filesystem workspace. The Explorer browses the open folder's files. ---
        services.AddSingleton<IWorkspaceService, WorkspaceService>();

        // M4.1: read-only code structure for the open workspace. Cached, rebuilt on change.
        // The ENGINE is now the default source of code structure. AbiProvider (the regex scanner)
        // is deliberately left in the codebase but no longer registered: one iteration with both
        // implementations present and only one active, so a behavioural difference can be found
        // and fixed before the fallback is removed.
        //
        // Analysis is asynchronous behind the synchronous IAbiProvider contract: Current returns
        // the last COMPLETED snapshot and Changed fires when a new one lands. Consumers already
        // listen for Changed, so no surface needed altering.
        services.AddSingleton<IAbiProvider>(sp => new EngineAbiProvider(
            sp.GetRequiredService<IWorkspaceService>(),
            sp.GetRequiredService<IEngineGateway>(),
            sp.GetRequiredService<IStatusService>()));
        services.AddSingleton<IFolderDialogService, WpfFolderDialogService>();

        // Toolchain configuration dialog. The view model is transient so each open edits a fresh
        // working copy; the dialog service resolves one per Show().
        services.AddTransient<ViewModels.ToolchainConfigViewModel>();
        services.AddSingleton<IToolchainConfigDialog>(sp =>
            new Dialogs.ToolchainConfigDialogService(
                () => sp.GetRequiredService<ViewModels.ToolchainConfigViewModel>()));

        // --- M6a: the engine gateway. One engine, one thread, serialised requests, every
        //     crossing traced. Opened lazily on first request, so a machine with no native
        //     engine still starts and runs - engine features simply report Unavailable. ---
        services.AddSingleton<IOperationLog>(_ => new OperationLog(appDataDirectory));
        services.AddSingleton<IEngineSessionFactory, InteropEngineSessionFactory>();
        services.AddSingleton<IEngineGateway>(sp => new EngineGateway(
            sp.GetRequiredService<IEngineSessionFactory>(),
            sp.GetRequiredService<IOperationLog>()));

        // --- M2-Persistence: remember the last session and recent folders. ---
        services.AddSingleton<ISessionStore>(_ => new JsonSessionStore(appDataDirectory));
        services.AddSingleton<IRecentWorkspaces>(_ => new RecentWorkspacesStore(appDataDirectory));

        // Two snapshot sources behind a router. The engine source is the production path
        // (capability-gated until the Phase 0a exports exist); the synthetic source backs the
        // labelled sample project. The router picks by path, so the project service sees one
        // source (Stage 7.1: all project structure flows through the snapshot seam).
        services.AddSingleton(_ => new EngineProjectSnapshotSource());
        services.AddSingleton(_ => new SyntheticProjectSnapshotSource());
        services.AddSingleton<IProjectSnapshotSource>(sp => new SnapshotSourceRouter(
            sp.GetRequiredService<EngineProjectSnapshotSource>(),
            sp.GetRequiredService<SyntheticProjectSnapshotSource>()));

        services.AddSingleton<IProjectService, ProjectService>();
    }

    /// <summary>ViewModels. Shell-level ones are singletons; document ones will be transient.</summary>
    private static void AddViewModels(this IServiceCollection services)
    {
        // The Output pane is also the log sink, so it must be a singleton and must be
        // resolvable as IOutputSink - the same object on both faces.
        services.AddSingleton<OutputPaneViewModel>();
        services.AddSingleton<IOutputSink>(sp => sp.GetRequiredService<OutputPaneViewModel>());

        services.AddSingleton<ExplorerPaneViewModel>();
        services.AddSingleton<FunctionsPaneViewModel>();
        services.AddSingleton<GeneratedTestStore>();
        // The toolchain configuration for the open project - loaded on open, saved on edit, and the
        // single source the generation coordinator reads to build the harness as declared.
        services.AddSingleton<IToolchainService, Services.Engine.ToolchainService>();
        services.AddSingleton<TestOperations>();
        services.AddSingleton<TestGenerationCoordinator>();
        services.AddSingleton<PropertiesPaneViewModel>();
        services.AddSingleton<ResultsPaneViewModel>();
        services.AddSingleton<SourceViewerPaneViewModel>();

        // --- Documents. The manager is the policy owner; the factory creates shell-owned
        //     kinds; the guard decides whether dirty documents may close. Welcome is transient
        //     so a closed-and-reopened document is genuinely fresh.
        services.AddTransient<WelcomeDocumentViewModel>();
        services.AddSingleton<IDocumentFactory>(sp =>
            new ShellDocumentFactory(sp.GetRequiredService<WelcomeDocumentViewModel>));

        // Owns source-file documents (M3): a source file opens as real, read-only text with a
        // per-line coverage overlay once tests have run. Ahead of the placeholder so FunctionSource
        // resolves here, not to a stand-in.
        services.AddSingleton<IDocumentFactory>(sp =>
            new SourceDocumentFactory(
                sp.GetRequiredService<IWorkspaceService>(),
                sp.GetRequiredService<IEngineGateway>(),
                sp.GetRequiredService<GeneratedTestStore>(),
                sp.GetRequiredService<IAbiProvider>(),
                sp.GetRequiredService<IUiDispatcher>(),
                sp.GetRequiredService<ISelectionContext>()));

        // Owns the Test Case Editor (WI-07): a test case opens as a real document scoped to its
        // function, the way VectorCAST scopes cases under a subprogram. Ahead of the placeholder,
        // which previously answered for this kind and rendered a "coming soon" page.
        services.AddSingleton<IDocumentFactory>(sp =>
            new TestEditorDocumentFactory(
                sp.GetRequiredService<GeneratedTestStore>(),
                sp.GetRequiredService<IUiDispatcher>()));

        // Registered AFTER the shell factory: the manager takes the first factory that accepts a
        // kind, so a real feature factory (Test Editor at M4, Source, Overview) will win over this
        // fallback once it ships. Until then, navigation targets render as honest placeholders
        // rather than throwing for want of an owner.
        services.AddSingleton<IDocumentFactory, PlaceholderDocumentFactory>();
        services.AddSingleton<IDocumentCloseGuard, AlwaysAllowCloseGuard>();
        services.AddSingleton<IDocumentManager>(sp =>
            new DocumentManager(
                sp.GetServices<IDocumentFactory>(),
                sp.GetRequiredService<IDocumentCloseGuard>()));

        // Coordinates session save/restore over the public service APIs. Registered here because
        // it depends on the document manager just declared.
        services.AddSingleton<SessionCoordinator>();

        services.AddSingleton<ShellCommandBuilder>();
        services.AddSingleton<ShellViewModel>();

        // The Output pane, exposed as a logging provider. Registering it INTO the container
        // lets the generic host discover it automatically, which sidesteps the ordering
        // trap of "configure logging, which needs the sink, which needs the container": the
        // provider is resolved lazily, after the graph is built, on the first log call.
        services.AddSingleton<ILoggerProvider>(sp =>
            new OutputSinkLoggerProvider(sp.GetRequiredService<IOutputSink>()));
    }

    /// <summary>
    /// The per-user directory for settings and layout: <c>%APPDATA%/CanDoIt/TestStudio</c>.
    /// </summary>
    /// <remarks>
    /// Reuses the <c>%APPDATA%/CanDoIt</c> root established by the Stage 4 P1 workspace store,
    /// with a <c>TestStudio</c> subfolder so this application's state never collides with the
    /// legacy WinForms app's. The directory is created lazily by the atomic writer, so a
    /// first run with no existing folder is normal, not an error.
    /// </remarks>
    private static string ResolveAppDataDirectory()
    {
        string roaming = Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData);
        return Path.Combine(roaming, "CanDoIt", "TestStudio");
    }

    /// <summary>Configures the logging stack. No provider is hard-coded outside this method.</summary>
    /// <remarks>
    /// The Output-pane provider is NOT added here - it is registered as an
    /// <c>ILoggerProvider</c> service in <see cref="AddViewModels"/> and discovered by the
    /// host automatically, which avoids resolving the container before it is built. This
    /// method owns only the providers that need no container state.
    /// </remarks>
    public static void ConfigureTestStudioLogging(this ILoggingBuilder logging)
    {
        logging.AddDebug();
        logging.SetMinimumLevel(LogLevel.Information);
    }
}
