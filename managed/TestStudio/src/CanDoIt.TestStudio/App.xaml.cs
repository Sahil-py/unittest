using System.Windows;
using CanDoIt.TestStudio.Core;
using CanDoIt.TestStudio.Core.Commands;
using CanDoIt.TestStudio.Core.Diagnostics;
using CanDoIt.TestStudio.Core.Settings;
using CanDoIt.TestStudio.Core.Theming;
using CanDoIt.TestStudio.Hosting;
using CanDoIt.TestStudio.Services.Diagnostics;
using CanDoIt.TestStudio.Theming;
using CanDoIt.TestStudio.ViewModels.Shell;
using CanDoIt.TestStudio.Views;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Hosting;
using Microsoft.Extensions.Logging;

namespace CanDoIt.TestStudio;

/// <summary>
/// Application entry point, composition root, and lifetime owner.
/// </summary>
/// <remarks>
/// <para>
/// HOST AND WPF SHARE ONE LIFETIME, ONE THREAD. The generic host normally blocks in
/// <c>Run()</c>, which would fight WPF's own message loop. So the host is STARTED here and
/// its message loop is WPF's: <see cref="OnStartup"/> builds and starts the host, resolves
/// the shell, and shows it; <see cref="OnExit"/> stops and disposes the host. There is no
/// second thread and no service locator - <see cref="App"/> is the only place that resolves
/// from the container, and it resolves exactly one thing: the shell window.
/// </para>
/// <para>
/// <see cref="App"/> implements <see cref="IApplicationControl"/> so that the Exit command,
/// defined in the WPF-free ViewModels layer, can ask for shutdown without referencing WPF.
/// </para>
/// </remarks>
public partial class App : Application, IApplicationControl
{
    private IHost? _host;

    /// <summary>The theme mechanism, exposed for early startup wiring.</summary>
    public IThemeApplier ThemeApplier { get; private set; } = null!;

    /// <inheritdoc />
    protected override void OnStartup(StartupEventArgs e)
    {
        base.OnStartup(e);

        // The applier wraps THIS Application and must exist before the container, which
        // hands it out as a singleton. Light is merged by App.xaml as the dev-time startup
        // theme (Stage 5.1 §1's product default is Dark; see the note in App.xaml).
        ThemeApplier = new WpfThemeApplier(this, ThemeVariant.Light);

        _host = Host.CreateDefaultBuilder()
            .ConfigureServices(services =>
                services.AddTestStudio(Dispatcher, this, ThemeApplier))
            .ConfigureLogging(logging => logging.ConfigureTestStudioLogging())
            .Build();

        Views.Diag.Begin();
        _host.Start();

        IServiceProvider services = _host.Services;

        // Surface UI-thread exceptions instead of letting them vanish. A XamlParseException
        // during template instantiation silently aborts part of the visual tree: the model
        // reports every surface as present and correct while the screen shows nothing. That
        // exact failure cost several debugging rounds, so it is now always reported.
        DispatcherUnhandledException += (_, args) =>
        {
            services.GetRequiredService<ILogger<App>>()
                .LogError(args.Exception, "Unhandled UI exception: {Message}", args.Exception.Message);
        };

        var timeline = services.GetRequiredService<StartupTimeline>();
        timeline.Mark("host started");

        ApplyPersistedSettings(services);
        timeline.Mark("settings applied");

        BuildCommands(services);
        timeline.Mark("commands registered");

        ShellWindow shell = services.GetRequiredService<ShellWindow>();
        MainWindow = shell;
        shell.Show();

        timeline.Mark("shell shown");

        // Build stamp: makes "is this the latest binary?" a fact rather than a guess.
        var built = System.IO.File.GetLastWriteTime(
            System.Reflection.Assembly.GetExecutingAssembly().Location);
        services.GetRequiredService<ILogger<App>>()
            .LogInformation("build: {Built:yyyy-MM-dd HH:mm:ss}", built);
        ReportStartupTimings(services, timeline);
    }

    /// <inheritdoc />
    protected override void OnExit(ExitEventArgs e)
    {
        // Orderly shutdown (Commandment 8). The shell already saved its state and disposed
        // its panes in Window.Closing; here the host stops and disposes every singleton,
        // which releases the settings service, registry and dispatcher wrapper. StopAsync is
        // bounded so a misbehaving service cannot hang exit.
        if (_host is not null)
        {
            _host.StopAsync(TimeSpan.FromSeconds(2)).GetAwaiter().GetResult();
            _host.Dispose();
            _host = null;
        }

        base.OnExit(e);
    }

    /// <inheritdoc />
    public void RequestExit() => Shutdown();

    /// <summary>Applies the persisted theme and reports any settings-load problem.</summary>
    private void ApplyPersistedSettings(IServiceProvider services)
    {
        var settings = services.GetRequiredService<ISettingsService>();
        string? problem = settings.Load();

        // Applying the persisted theme is idempotent - Apply is a no-op when it matches the
        // already-merged default (Task 1) - so no check is needed here.
        ThemeApplier.Apply(settings.Current.Theme);

        if (problem is not null)
        {
            // Reported, never swallowed (Stage 6 §13). The Output pane is already a log sink
            // by this point, so this reaches the user's view as well as Debug.
            services.GetRequiredService<ILogger<App>>().LogWarning("{Problem}", problem);
        }
    }

    /// <summary>Populates the command registry via the shell command builder.</summary>
    private static void BuildCommands(IServiceProvider services)
    {
        var registry = services.GetRequiredService<ICommandRegistry>();
        var builder = services.GetRequiredService<ShellCommandBuilder>();
        builder.RegisterAll(registry);
    }

    /// <summary>
    /// Logs startup phase timings. Measurement only - Stage 6 §10 wants the numbers, not a
    /// speculative optimisation.
    /// </summary>
    private static void ReportStartupTimings(IServiceProvider services, IStartupTimeline timeline)
    {
        var logger = services.GetRequiredService<ILogger<App>>();

        foreach (StartupMark mark in timeline.Marks)
        {
            logger.LogInformation("startup: {Phase} at {Elapsed} ms",
                mark.Name, (int)mark.Elapsed.TotalMilliseconds);
        }

        logger.LogInformation("startup: total {Elapsed} ms",
            (int)timeline.Total.TotalMilliseconds);
    }
}
