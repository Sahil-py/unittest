namespace CanDoIt.TestStudio.Services.Settings;

/// <summary>Writes files so that a crash mid-write cannot destroy the previous contents.</summary>
/// <remarks>
/// Carried forward from the Stage 4 P1 workspace store, where the pattern was validated.
/// A plain File.WriteAllText truncates first and writes second: a power loss between the
/// two leaves a zero-length file, and the user's settings or layout are gone. Writing to a
/// sibling temp file and moving it means the destination is only ever the old contents or
/// the new ones.
/// </remarks>
internal static class AtomicFile
{
    /// <summary>Writes <paramref name="contents"/> to <paramref name="path"/> atomically.</summary>
    public static void WriteAllText(string path, string contents)
    {
        string? directory = Path.GetDirectoryName(path);
        if (!string.IsNullOrEmpty(directory))
        {
            Directory.CreateDirectory(directory);
        }

        string temporary = path + ".tmp";
        File.WriteAllText(temporary, contents);
        File.Move(temporary, path, overwrite: true);
    }
}
