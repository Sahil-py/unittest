using CanDoIt.TestStudio.Core.Settings;

namespace CanDoIt.TestStudio.Services.Settings;

/// <summary>Stores the docking layout as a text file beside the settings.</summary>
/// <remarks>
/// Kept in its own file rather than inside settings.json because the payload is large,
/// belongs to the docking framework, and changes shape when that framework updates. One
/// corrupt layout must not also cost the user their theme and window placement.
/// </remarks>
public sealed class LayoutStore : ILayoutStore
{
    private readonly string _filePath;

    /// <summary>Creates a store writing <c>layout.xml</c> into <paramref name="directory"/>.</summary>
    public LayoutStore(string directory)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(directory);
        _filePath = Path.Combine(directory, "layout.xml");
    }

    /// <inheritdoc />
    public string? Load()
    {
        try
        {
            if (!File.Exists(_filePath))
            {
                return null;
            }

            string layout = File.ReadAllText(_filePath);

            // An empty file is indistinguishable from a truncated write. Treating it as
            // "no layout" yields the default arrangement instead of an obscure parse error
            // from deep inside the docking framework.
            return string.IsNullOrWhiteSpace(layout) ? null : layout;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return null;
        }
    }

    /// <inheritdoc />
    public void Save(string layout)
    {
        try
        {
            AtomicFile.WriteAllText(_filePath, layout);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
        }
    }

    /// <inheritdoc />
    public void Clear()
    {
        try
        {
            if (File.Exists(_filePath))
            {
                File.Delete(_filePath);
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
        }
    }
}
