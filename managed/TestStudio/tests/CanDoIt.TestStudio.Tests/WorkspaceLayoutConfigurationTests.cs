using System.Collections.Generic;
using System.Linq;
using CanDoIt.TestStudio.Core.Workspace;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// WI-38 — an explicitly stated include path must win over an inferred one, and the caller must be
/// able to tell which it got.
/// </summary>
/// <remarks>
/// Inference collects every directory that happens to contain a header, so which of several
/// configuration headers wins is decided by iteration order rather than by the user. On the FreeRTOS
/// corpus that selected a <c>FreeRTOSConfig.h</c> nobody chose, and the engine then reported two
/// functions that do not exist in the user's build — with no diagnostic anywhere.
///
/// A tool that cannot state which configuration it tested cannot support certification, so the
/// distinction is asserted here rather than left to convention.
/// </remarks>
public sealed class WorkspaceLayoutConfigurationTests
{
    private static Workspace WorkspaceWith(params string[] relativePaths)
    {
        var children = new List<WorkspaceItem>();
        foreach (string rel in relativePaths)
        {
            string full = @"C:\proj\" + rel.Replace('/', '\\');
            children.Add(WorkspaceItem.File(System.IO.Path.GetFileName(full), full));
        }

        WorkspaceItem root = WorkspaceItem.Folder("proj", @"C:\proj", children);
        return new Workspace("proj", @"C:\proj", root);
    }

    [Fact]
    public void Explicit_include_dirs_win_over_inference()
    {
        Workspace ws = WorkspaceWith("a.c", "inc/a.h", "other/config.h");

        WorkspaceLayout.Inputs inputs =
            WorkspaceLayout.Derive(ws, [@"C:\chosen\include"]);

        Assert.False(inputs.IncludeDirsAreInferred);
        Assert.Equal([@"C:\chosen\include"], inputs.IncludeDirs);

        // The directory holding `other/config.h` must NOT leak in. That leak is the whole defect:
        // a config header the user never selected silently joining the search path.
        Assert.DoesNotContain(inputs.IncludeDirs, d => d.Contains("other"));
    }

    [Fact]
    public void Inference_is_used_only_as_a_fallback_and_says_so()
    {
        Workspace ws = WorkspaceWith("a.c", "inc/a.h");

        WorkspaceLayout.Inputs inputs = WorkspaceLayout.Derive(ws);

        Assert.True(inputs.IncludeDirsAreInferred);   // callers can warn instead of implying intent
        Assert.NotEmpty(inputs.IncludeDirs);
    }

    [Fact]
    public void Sources_are_collected_the_same_way_either_route()
    {
        Workspace ws = WorkspaceWith("a.c", "b.c", "inc/a.h");

        WorkspaceLayout.Inputs inferred = WorkspaceLayout.Derive(ws);
        WorkspaceLayout.Inputs stated = WorkspaceLayout.Derive(ws, [@"C:\chosen"]);

        // Only the include path is configurable; the unit set must not shift underneath it, or a
        // configuration change would silently become a scope change.
        Assert.Equal(inferred.Sources.Count, stated.Sources.Count);
        Assert.Equal(2, stated.Sources.Count);
    }
}
