namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Locates source files on disk so tests can inspect the artifacts under review rather
/// than their compiled output.
/// </summary>
/// <remarks>
/// Tests run from <c>bin/x64/Debug/net8.0</c>, which is an implementation detail of the
/// build and will change. Walking up to the solution file anchors on something stable and
/// meaningful instead of counting <c>..</c> segments - a relative path with six parent
/// steps breaks silently the first time anyone changes the output layout.
/// </remarks>
internal static class RepositoryLayout
{
    private const string SolutionFileName = "CanDoIt.TestStudio.sln";

    /// <summary>The directory containing the Test Studio solution file.</summary>
    /// <exception cref="InvalidOperationException">
    /// Thrown when the solution cannot be found, which means the test assembly was run
    /// from an unexpected location. Failing loudly beats silently testing nothing.
    /// </exception>
    public static DirectoryInfo SolutionDirectory { get; } = FindSolutionDirectory();

    /// <summary>The WPF application project directory, which owns the theme dictionaries.</summary>
    public static DirectoryInfo AppProjectDirectory { get; } =
        new(Path.Combine(SolutionDirectory.FullName, "src", "CanDoIt.TestStudio"));

    /// <summary>Full path to a resource dictionary in the app project's Themes folder.</summary>
    public static string ThemeFile(string fileName) =>
        Path.Combine(AppProjectDirectory.FullName, "Themes", fileName);

    /// <summary>Full path to a source file in the app project's Views folder.</summary>
    public static string ViewFile(string fileName) =>
        Path.Combine(AppProjectDirectory.FullName, "Views", fileName);

    private static DirectoryInfo FindSolutionDirectory()
    {
        DirectoryInfo? directory = new(AppContext.BaseDirectory);

        while (directory is not null)
        {
            if (File.Exists(Path.Combine(directory.FullName, SolutionFileName)))
            {
                return directory;
            }

            directory = directory.Parent;
        }

        throw new InvalidOperationException(
            $"Could not locate {SolutionFileName} above {AppContext.BaseDirectory}. " +
            "Tests must run from within the solution tree.");
    }
}
