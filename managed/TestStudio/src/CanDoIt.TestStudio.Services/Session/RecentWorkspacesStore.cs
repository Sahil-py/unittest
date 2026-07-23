using System.Text.Json;
using CanDoIt.TestStudio.Core.Session;
using CanDoIt.TestStudio.Services.Settings;

namespace CanDoIt.TestStudio.Services.Session;

/// <summary>Stores the Recent Workspaces list as <c>recent-workspaces.json</c>.</summary>
/// <remarks>
/// Independent of the session (Commandment 10 and the milestone rule): it survives a corrupt or
/// disabled session so the user can always reopen a recent folder. Entries whose folder no longer
/// exists are pruned whenever the list is read or changed, so a dead path is never offered.
/// </remarks>
public sealed class RecentWorkspacesStore : IRecentWorkspaces
{
    /// <summary>The persisted shape. Versioned like every other stored file.</summary>
    private sealed record Persisted(int Version, List<RecentWorkspace> Items);

    private const int Version = 1;

    private static readonly JsonSerializerOptions Options = new() { WriteIndented = true };

    private readonly string _filePath;
    private readonly int _max;
    private readonly Func<string, bool> _folderExists;
    private readonly List<RecentWorkspace> _items = [];

    /// <summary>Creates the store.</summary>
    /// <param name="directory">Where <c>recent-workspaces.json</c> lives.</param>
    /// <param name="max">Maximum entries kept (default 10).</param>
    /// <param name="folderExists">Existence probe; defaults to <see cref="Directory.Exists"/>.</param>
    public RecentWorkspacesStore(string directory, int max = 10, Func<string, bool>? folderExists = null)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(directory);
        _filePath = Path.Combine(directory, "recent-workspaces.json");
        _max = max > 0 ? max : 10;
        _folderExists = folderExists ?? Directory.Exists;

        Load();
    }

    /// <inheritdoc />
    public event EventHandler? Changed;

    /// <inheritdoc />
    public IReadOnlyList<RecentWorkspace> Items => _items.ToArray();

    /// <inheritdoc />
    public void Add(string path)
    {
        if (string.IsNullOrWhiteSpace(path))
        {
            return;
        }

        string full;
        try
        {
            full = Path.GetFullPath(path);
        }
        catch (Exception ex) when (ex is ArgumentException or NotSupportedException or PathTooLongException)
        {
            return;
        }

        // De-duplicate (case-insensitive, as Windows paths are), then push to the front as the
        // most recent, cap the length, and drop any entries whose folder has since vanished.
        _items.RemoveAll(r => PathsEqual(r.Path, full));
        _items.Insert(0, new RecentWorkspace(full, DateTimeOffset.Now));
        PruneMissing();
        if (_items.Count > _max)
        {
            _items.RemoveRange(_max, _items.Count - _max);
        }

        Save();
        Changed?.Invoke(this, EventArgs.Empty);
    }

    private void PruneMissing() => _items.RemoveAll(r => !_folderExists(r.Path));

    private static bool PathsEqual(string a, string b) =>
        string.Equals(a, b, StringComparison.OrdinalIgnoreCase);

    private void Load()
    {
        try
        {
            if (!File.Exists(_filePath))
            {
                return;
            }

            string json = File.ReadAllText(_filePath);
            if (string.IsNullOrWhiteSpace(json))
            {
                return;
            }

            Persisted? data = JsonSerializer.Deserialize<Persisted>(json, Options);
            if (data is null || data.Version != Version || data.Items is null)
            {
                return;
            }

            _items.Clear();
            _items.AddRange(data.Items.OrderByDescending(r => r.LastOpened));
            PruneMissing();
            if (_items.Count > _max)
            {
                _items.RemoveRange(_max, _items.Count - _max);
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException)
        {
            _items.Clear();
        }
    }

    private void Save()
    {
        try
        {
            AtomicFile.WriteAllText(_filePath, JsonSerializer.Serialize(new Persisted(Version, _items), Options));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
        }
    }
}
