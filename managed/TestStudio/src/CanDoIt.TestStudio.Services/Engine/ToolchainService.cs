using System.Text.Json;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Workspace;

namespace CanDoIt.TestStudio.Services.Engine;

/// <summary>
/// The toolchain configuration for the open project, persisted beside it and reloaded on open.
/// </summary>
/// <remarks>
/// Persisted to <c>&lt;workspace&gt;/.candoit/toolchain.json</c> - inside the project tree, because
/// the configuration belongs to the code under test and must travel with it (into version control,
/// to a colleague, to CI). Opening a workspace loads its configuration; closing clears it back to
/// <see cref="ToolchainConfiguration.None"/> so a stale compiler never leaks into a different project.
/// </remarks>
public sealed class ToolchainService : IToolchainService, IDisposable
{
    private const string ConfigDir = ".candoit";
    private const string ConfigFile = "toolchain.json";

    private static readonly JsonSerializerOptions Json = new() { WriteIndented = true };

    private readonly IWorkspaceService _workspace;
    private ToolchainConfiguration _current = ToolchainConfiguration.None;

    /// <summary>Creates the service and begins tracking the open workspace.</summary>
    public ToolchainService(IWorkspaceService workspace)
    {
        _workspace = workspace ?? throw new ArgumentNullException(nameof(workspace));
        _workspace.CurrentChanged += OnWorkspaceChanged;
        Load();
    }

    /// <inheritdoc />
    public ToolchainConfiguration Current => _current;

    /// <inheritdoc />
    public event EventHandler? Changed;

    /// <inheritdoc />
    public void Set(ToolchainConfiguration configuration)
    {
        _current = configuration ?? ToolchainConfiguration.None;
        Save();
        Changed?.Invoke(this, EventArgs.Empty);
    }

    /// <inheritdoc />
    public void Dispose() => _workspace.CurrentChanged -= OnWorkspaceChanged;

    private void OnWorkspaceChanged(object? sender, EventArgs e)
    {
        Load();
        Changed?.Invoke(this, EventArgs.Empty);
    }

    private string? ConfigPath()
    {
        string? root = _workspace.Current?.RootPath;
        return string.IsNullOrEmpty(root) ? null : Path.Combine(root, ConfigDir, ConfigFile);
    }

    private void Load()
    {
        // No workspace, or no saved configuration, means the pre-configuration default - NOT an
        // error. A project that has never been configured still opens; it just cannot run until a
        // compiler is chosen, which the UI surfaces.
        _current = ToolchainConfiguration.None;
        string? path = ConfigPath();
        if (path is null || !File.Exists(path))
        {
            return;
        }

        try
        {
            Persisted? loaded = JsonSerializer.Deserialize<Persisted>(File.ReadAllText(path), Json);
            if (loaded is not null)
            {
                _current = loaded.ToConfiguration();
            }
        }
        catch (Exception ex) when (ex is IOException or JsonException or UnauthorizedAccessException)
        {
            // A corrupt or unreadable file must not stop the project opening. Fall back to None;
            // the next Save rewrites it cleanly once the user reconfigures.
            _current = ToolchainConfiguration.None;
        }
    }

    private void Save()
    {
        string? path = ConfigPath();
        if (path is null)
        {
            return;   // nothing open to persist against; the in-memory value still applies this session
        }

        try
        {
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllText(path, JsonSerializer.Serialize(Persisted.From(_current), Json));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            // Persisting failed (read-only tree, permissions). The configuration still applies for
            // this session; losing it on restart is better than refusing to configure at all.
        }
    }

    // A plain DTO so the persisted shape is explicit and stable, independent of the record's ctor.
    private sealed class Persisted
    {
        public string CompilerId { get; set; } = string.Empty;
        public string CompilerPath { get; set; } = string.Empty;
        public List<string> IncludeDirs { get; set; } = [];
        public List<string> Defines { get; set; } = [];
        public List<string> Flags { get; set; } = [];

        public static Persisted From(ToolchainConfiguration c) => new()
        {
            CompilerId = c.CompilerId,
            CompilerPath = c.CompilerPath,
            IncludeDirs = [.. c.IncludeDirs],
            Defines = [.. c.Defines],
            Flags = [.. c.Flags],
        };

        public ToolchainConfiguration ToConfiguration() =>
            new(CompilerId ?? string.Empty, CompilerPath ?? string.Empty,
                IncludeDirs ?? [], Defines ?? [], Flags ?? []);
    }
}
