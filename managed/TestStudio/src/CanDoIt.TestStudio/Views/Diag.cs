using System.IO;

namespace CanDoIt.TestStudio.Views;

/// <summary>
/// A dead-simple always-on trace to a file, for diagnosing behaviour that only reproduces under
/// real user input - where synthetic clicks and in-process self-tests do not reach.
/// </summary>
/// <remarks>
/// Writes to <c>%APPDATA%\CanDoIt\TestStudio\diag.log</c>. Each run truncates the file so the log
/// reflects exactly one session. This exists because pane hide/restore failed only under a real
/// mouse gesture, which no automated harness in this environment could reproduce; the only way to
/// see the true state was to have the running app record it.
/// </remarks>
internal static class Diag
{
    private static readonly object Gate = new();

    private static readonly string Path = System.IO.Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
        "CanDoIt", "TestStudio", "diag.log");

    /// <summary>Starts a fresh log for this session.</summary>
    public static void Begin()
    {
        try
        {
            Directory.CreateDirectory(System.IO.Path.GetDirectoryName(Path)!);
            File.WriteAllText(Path, $"=== diag {DateTime.Now:HH:mm:ss} ===\n");
        }
        catch
        {
            // Diagnostics must never take the app down.
        }
    }

    /// <summary>Appends one timestamped line.</summary>
    public static void Log(string message)
    {
        try
        {
            lock (Gate)
            {
                File.AppendAllText(Path, $"{DateTime.Now:HH:mm:ss.fff}  {message}\n");
            }
        }
        catch
        {
        }
    }
}
