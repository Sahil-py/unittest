using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Workspace;

namespace CanDoIt.TestStudio.Services.Abi;

/// <summary>
/// Default <see cref="IAbiProvider"/>: builds the code snapshot from the open workspace.
/// </summary>
/// <remarks>
/// <para>
/// Caches by workspace instance and rebuilds only when the workspace changes, because a snapshot
/// is expensive relative to how often it is read - the Function Browser queries it on every
/// document activation. Access is guarded by a lock, so background callers and the UI thread can
/// share one provider.
/// </para>
/// <para>
/// Built lazily on first read rather than eagerly on workspace change, so opening a folder stays
/// fast and the cost is paid only if something actually asks for code structure.
/// </para>
/// </remarks>
public sealed class AbiProvider : IAbiProvider, IDisposable
{
    /// <summary>Files treated as translation units. Anything else is not code we can read.</summary>
    private static readonly HashSet<string> SourceExtensions = new(StringComparer.OrdinalIgnoreCase)
    {
        ".c", ".h", ".cpp", ".cc", ".cxx", ".hpp", ".hh", ".hxx",
    };

    private readonly IWorkspaceService _workspace;
    private readonly object _gate = new();

    private IAbiSnapshot? _cache;
    private Core.Workspace.Workspace? _cachedFor;
    private bool _disposed;

    /// <summary>Creates the provider over the workspace it reads.</summary>
    public AbiProvider(IWorkspaceService workspace)
    {
        _workspace = workspace ?? throw new ArgumentNullException(nameof(workspace));
        _workspace.CurrentChanged += OnWorkspaceChanged;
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
                Core.Workspace.Workspace? workspace = _workspace.Current;

                // Reference identity is the cache key: WorkspaceService produces a NEW immutable
                // workspace per open, so a different instance means genuinely different content.
                if (_cache is not null && ReferenceEquals(_cachedFor, workspace))
                {
                    return _cache;
                }

                _cache = workspace is null ? AbiSnapshot.Empty : Build(workspace);
                _cachedFor = workspace;
                return _cache;
            }
        }
    }

    private void OnWorkspaceChanged(object? sender, EventArgs e)
    {
        lock (_gate)
        {
            _cache = null;
            _cachedFor = null;
        }

        Changed?.Invoke(this, EventArgs.Empty);
    }

    private static IAbiSnapshot Build(Core.Workspace.Workspace workspace)
    {
        var units = new List<ITranslationUnit>();
        Collect(workspace.Root, units);
        return new AbiSnapshot(units);
    }

    private static void Collect(WorkspaceItem item, List<ITranslationUnit> units)
    {
        if (item.Kind == WorkspaceItemKind.File)
        {
            if (SourceExtensions.Contains(item.Extension))
            {
                units.Add(new TranslationUnit(item.Name, item.FullPath, Read(item.FullPath)));
            }

            return;
        }

        foreach (WorkspaceItem child in item.Children)
        {
            Collect(child, units);
        }
    }

    /// <summary>Reads and extracts one unit. An unreadable file yields no functions, never a fault.</summary>
    private static IReadOnlyList<IFunctionSymbol> Read(string path)
    {
        try
        {
            return CFunctionExtractor.Extract(File.ReadAllText(path), path);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            // A file that cannot be read still appears as a translation unit, just an empty one:
            // the workspace tree and the snapshot must not disagree about which files exist.
            return [];
        }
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
    }
}
