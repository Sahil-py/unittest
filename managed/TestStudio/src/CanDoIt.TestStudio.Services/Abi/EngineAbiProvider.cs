using CanDoIt.TestStudio.Core;
using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Workspace;

namespace CanDoIt.TestStudio.Services.Abi;

/// <summary>
/// An <see cref="IAbiProvider"/> whose function model comes from the REAL engine.
/// </summary>
/// <remarks>
/// <para>
/// Deliberately implements the EXISTING provider contract, so every surface already reading it -
/// the Function Browser, Function Details - is driven by engine semantics without changing.
/// </para>
/// <para>
/// ANALYSIS IS ASYNCHRONOUS; the contract is not. <see cref="Current"/> returns the most recent
/// COMPLETED snapshot and never blocks: parsing a real project takes far too long to hold a
/// property getter. A workspace change starts a new analysis and <see cref="Changed"/> is raised
/// when it lands, which is exactly the signal consumers already listen for.
/// </para>
/// <para>
/// The inputs are inferred from the open workspace because no project configuration exists yet:
/// sources are its C files, and include directories are the folders that actually contain
/// headers. That inference is the minimum needed to analyse at all, and it is the first thing a
/// real project model should replace.
/// </para>
/// </remarks>
public sealed class EngineAbiProvider : IAbiProvider, IDisposable
{
    private static readonly HashSet<string> SourceExtensions =
        new(StringComparer.OrdinalIgnoreCase) { ".c", ".cpp", ".cc", ".cxx" };

    private static readonly HashSet<string> HeaderExtensions =
        new(StringComparer.OrdinalIgnoreCase) { ".h", ".hpp", ".hh", ".hxx" };

    private readonly IWorkspaceService _workspace;
    private readonly IEngineGateway _gateway;
    private readonly IStatusService _status;
    private readonly object _gate = new();

    private IAbiSnapshot _current = AbiSnapshot.Empty;
    private DiagnosticSummary _diagnostics = DiagnosticSummary.None;
    private CancellationTokenSource? _inFlight;
    private bool _disposed;

    /// <summary>Creates the provider. No analysis runs until a workspace is open.</summary>
    public EngineAbiProvider(IWorkspaceService workspace, IEngineGateway gateway, IStatusService status)
    {
        _workspace = workspace ?? throw new ArgumentNullException(nameof(workspace));
        _gateway = gateway ?? throw new ArgumentNullException(nameof(gateway));
        _status = status ?? throw new ArgumentNullException(nameof(status));

        _workspace.CurrentChanged += OnWorkspaceChanged;

        if (_workspace.Current is not null)
        {
            BeginAnalysis();
        }
    }

    /// <inheritdoc />
    public event EventHandler? Changed;

    /// <inheritdoc />
    public IAbiSnapshot Current
    {
        get
        {
            lock (_gate)
            {
                return _current;
            }
        }
    }

    /// <summary>Diagnostics from the most recent completed analysis.</summary>
    public DiagnosticSummary Diagnostics
    {
        get
        {
            lock (_gate)
            {
                return _diagnostics;
            }
        }
    }

    /// <summary>Runs an analysis and waits for it, for callers that need a definite answer.</summary>
    /// <remarks>
    /// Used by tests and by any caller that must observe the result of one specific analysis
    /// rather than whatever happens to be current. Production surfaces use <see cref="Current"/>
    /// plus <see cref="Changed"/>.
    /// </remarks>
    public async Task<EngineResult<AnalysisReport>> AnalyzeAsync(CancellationToken cancellationToken)
    {
        AnalysisRequest? request = BuildRequest();
        if (request is null)
        {
            Publish(AnalysisReport.Empty);
            return EngineResult<AnalysisReport>.Ok(AnalysisReport.Empty, Guid.Empty, TimeSpan.Zero);
        }

        // IMMEDIATE, HONEST FEEDBACK. Analysis of a real project takes minutes and the engine
        // cannot report progress, so this states what is happening and how much work it is -
        // never a percentage, which would be fabricated.
        _status.Set($"Analysing {request.Name} ({request.SourceFiles.Count} source files)...");

        EngineResult<AnalysisReport> result = await _gateway
            .AnalyzeAsync(request, cancellationToken)
            .ConfigureAwait(false);

        if (result.IsSuccess && result.Value is not null)
        {
            Publish(result.Value);
            _status.Set(Describe(result.Value, result.Duration));
        }
        else
        {
            // A failed analysis leaves the previous snapshot in place rather than blanking the
            // UI; the failure is already traced in the operation log.
            _status.Set($"Analysis failed: {result.Message}");
        }

        return result;
    }

    /// <summary>States what the analysis found, including whether the code actually parsed.</summary>
    private static string Describe(AnalysisReport report, TimeSpan duration)
    {
        int functions = report.Snapshot.FunctionCount;
        int units = report.Snapshot.TranslationUnits.Count;
        DiagnosticSummary d = report.Diagnostics;

        string health = d.Health switch
        {
            AnalysisHealth.Errors => $" - {d.Error + d.Fatal} error(s), {d.Warning} warning(s)",
            AnalysisHealth.Warnings => $" - {d.Warning} warning(s)",
            _ => string.Empty,
        };

        return $"Analysed {units} unit(s), {functions} function(s) in {duration.TotalSeconds:F1}s{health}";
    }

    private void OnWorkspaceChanged(object? sender, EventArgs e)
    {
        // A closed workspace has nothing to analyse: clear immediately rather than leaving the
        // previous project's functions on screen.
        if (_workspace.Current is null)
        {
            Publish(AnalysisReport.Empty);
            return;
        }

        BeginAnalysis();
    }

    /// <summary>Starts an analysis, abandoning any still running for an older workspace.</summary>
    private void BeginAnalysis()
    {
        CancellationTokenSource cts;
        lock (_gate)
        {
            _inFlight?.Cancel();
            _inFlight?.Dispose();
            _inFlight = cts = new CancellationTokenSource();
        }

        _ = Task.Run(async () =>
        {
            try
            {
                await AnalyzeAsync(cts.Token).ConfigureAwait(false);
            }
            catch (Exception)
            {
                // Never let a background analysis fault the process. The gateway already turns
                // engine failures into results; this guards only against the unexpected.
            }
        });
    }

    /// <summary>Builds the request from the open workspace, or null when there is nothing to do.</summary>
    private AnalysisRequest? BuildRequest()
    {
        Core.Workspace.Workspace? workspace = _workspace.Current;
        if (workspace is null)
        {
            return null;
        }

        // Shared with test generation - see WorkspaceLayout. Two independent inferences once
        // disagreed, which made a configuration difference look like a capability difference.
        Core.Workspace.WorkspaceLayout.Inputs inputs = Core.Workspace.WorkspaceLayout.Derive(workspace);

        return inputs.IsEmpty
            ? null
            : new AnalysisRequest(workspace.Name, inputs.Sources, inputs.IncludeDirs);
    }


    private void Publish(AnalysisReport report)
    {
        lock (_gate)
        {
            _current = report.Snapshot;
            _diagnostics = report.Diagnostics;
        }

        Changed?.Invoke(this, EventArgs.Empty);
    }

    /// <inheritdoc />
    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }

        _disposed = true;
        _workspace.CurrentChanged -= OnWorkspaceChanged;

        lock (_gate)
        {
            _inFlight?.Cancel();
            _inFlight?.Dispose();
            _inFlight = null;
        }
    }
}
