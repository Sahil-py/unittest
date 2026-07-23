namespace CanDoIt.TestStudio.Core.Workspace;

/// <summary>
/// Derives the compilation inputs - source files and include directories - from an open workspace.
/// </summary>
/// <remarks>
/// Extracted so ANALYSIS and TEST GENERATION derive them the same way. When the two disagreed on
/// the include path, the engine analysed one set of code and generated against another, and the
/// difference showed up as a capability gap rather than a configuration one. One rule, one place.
///
/// Inference - a directory containing a header becomes a search path - is now the FALLBACK, used
/// only when no explicit include path is supplied, and the result reports which was used.
///
/// The severity of getting this wrong was understated for a long time. It is not merely
/// "insufficient for projects that select a port or variant": a guessed include path can select a
/// configuration header the user never chose, and the engine will then confidently analyse code
/// that is not in their build. That is a correctness problem, not a convenience gap.
/// </remarks>
public static class WorkspaceLayout
{
    private static readonly HashSet<string> SourceExtensions =
        new(StringComparer.OrdinalIgnoreCase) { ".c", ".cpp", ".cc", ".cxx" };

    private static readonly HashSet<string> HeaderExtensions =
        new(StringComparer.OrdinalIgnoreCase) { ".h", ".hpp", ".hh", ".hxx" };

    /// <summary>Source files and include directories for a workspace.</summary>
    /// <param name="IncludeDirsAreInferred">
    /// True when the include path was GUESSED from where headers happen to live, rather than stated
    /// by the user. Callers must be able to say which, because the two are not equally trustworthy.
    /// </param>
    public readonly record struct Inputs(
        IReadOnlyList<string> Sources,
        IReadOnlyList<string> IncludeDirs,
        bool IncludeDirsAreInferred)
    {
        public bool IsEmpty => Sources.Count == 0;
    }

    /// <summary>
    /// Derives compilation inputs, using an EXPLICIT include path when one is supplied.
    /// </summary>
    /// <remarks>
    /// Explicit beats inferred, always. Inference exists so an unconfigured workspace still does
    /// something useful, not as a silent default - and the result now says which it was.
    ///
    /// Why this matters more than it looks: inference picks up every directory containing a header,
    /// so which of several config headers wins is decided by iteration order. On the FreeRTOS corpus
    /// that selected a `FreeRTOSConfig.h` the user never chose, and the engine then reported two
    /// functions that do not exist in their build - with no diagnostic. A tool that cannot state
    /// which configuration it tested cannot support certification.
    /// </remarks>
    public static Inputs Derive(Workspace? workspace, IReadOnlyList<string>? explicitIncludeDirs = null)
    {
        if (workspace is null)
        {
            return new Inputs([], [], IncludeDirsAreInferred: false);
        }

        var sources = new List<string>();
        var inferred = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        Collect(workspace.Root, sources, inferred);

        if (explicitIncludeDirs is { Count: > 0 })
        {
            return new Inputs(sources, explicitIncludeDirs.ToArray(), IncludeDirsAreInferred: false);
        }

        return new Inputs(sources, inferred.ToArray(), IncludeDirsAreInferred: true);
    }

    private static void Collect(WorkspaceItem item, List<string> sources, HashSet<string> includeDirs)
    {
        if (item.Kind == WorkspaceItemKind.File)
        {
            if (SourceExtensions.Contains(item.Extension))
            {
                sources.Add(item.FullPath);
            }
            else if (HeaderExtensions.Contains(item.Extension))
            {
                string? directory = Path.GetDirectoryName(item.FullPath);
                if (!string.IsNullOrEmpty(directory))
                {
                    includeDirs.Add(directory);
                }
            }

            return;
        }

        foreach (WorkspaceItem child in item.Children)
        {
            Collect(child, sources, includeDirs);
        }
    }
}
