using CanDoIt.TestStudio.Core.Settings;
using CanDoIt.TestStudio.Core.Theming;
using CanDoIt.TestStudio.Services.Settings;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Verifies that settings persistence NEVER prevents the application starting.
/// </summary>
/// <remarks>
/// These target Stage 6 §13's rule that corrupt settings are reported and replaced with
/// defaults, never silently swallowed and never fatal. Each test uses a fresh temp
/// directory so they are independent and leave nothing behind.
/// </remarks>
public sealed class SettingsServiceTests : IDisposable
{
    private readonly string _directory =
        Path.Combine(Path.GetTempPath(), "candoit-settings-" + Guid.NewGuid().ToString("N"));

    public void Dispose()
    {
        if (Directory.Exists(_directory))
        {
            Directory.Delete(_directory, recursive: true);
        }
    }

    [Fact]
    public void Missing_file_loads_defaults_without_a_reported_problem()
    {
        var service = new SettingsService(_directory);

        string? problem = service.Load();

        // First run is normal, not a fault: no problem string, and defaults applied.
        Assert.Null(problem);
        Assert.Equal(ThemeVariant.Light, service.Current.Theme);
    }

    [Fact]
    public void Round_trip_preserves_values()
    {
        var writer = new SettingsService(_directory);
        writer.Current.Theme = ThemeVariant.Light;
        writer.Current.Window = new WindowPlacement
        {
            Left = 10, Top = 20, Width = 800, Height = 600, IsMaximized = true
        };
        writer.Save();

        var reader = new SettingsService(_directory);
        Assert.Null(reader.Load());
        Assert.Equal(ThemeVariant.Light, reader.Current.Theme);
        Assert.NotNull(reader.Current.Window);
        Assert.True(reader.Current.Window!.IsMaximized);
        Assert.Equal(800, reader.Current.Window.Width);
    }

    [Fact]
    public void Corrupt_file_is_reported_and_replaced_with_defaults()
    {
        Directory.CreateDirectory(_directory);
        File.WriteAllText(Path.Combine(_directory, "settings.json"), "{ this is not json");

        var service = new SettingsService(_directory);
        string? problem = service.Load();

        // The failure is SURFACED (non-null reason) rather than hidden, and the application
        // still gets usable defaults.
        Assert.NotNull(problem);
        Assert.Equal(ThemeVariant.Light, service.Current.Theme);
    }

    [Fact]
    public void Settings_from_a_newer_schema_are_refused_and_left_on_disk()
    {
        Directory.CreateDirectory(_directory);
        string path = Path.Combine(_directory, "settings.json");
        string original = $"{{ \"SchemaVersion\": {UserSettings.CurrentSchemaVersion + 5} }}";
        File.WriteAllText(path, original);

        var service = new SettingsService(_directory);
        string? problem = service.Load();

        // A newer file must not be read (fields would be lost) and must not be overwritten
        // by a subsequent Save until the user changes something - so the file is untouched.
        Assert.NotNull(problem);
        Assert.Equal(original, File.ReadAllText(path));
    }
}
