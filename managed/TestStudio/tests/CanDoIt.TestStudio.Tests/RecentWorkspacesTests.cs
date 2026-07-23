using CanDoIt.TestStudio.Core.Session;
using CanDoIt.TestStudio.Services.Session;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies Recent Workspaces ordering, de-duplication, capping, and pruning.</summary>
public sealed class RecentWorkspacesTests : IDisposable
{
    private readonly string _dir =
        Path.Combine(Path.GetTempPath(), "candoit-recent-" + Guid.NewGuid().ToString("N"));

    public RecentWorkspacesTests() => Directory.CreateDirectory(_dir);

    public void Dispose()
    {
        if (Directory.Exists(_dir))
        {
            Directory.Delete(_dir, recursive: true);
        }
    }

    /// <summary>A store whose existence probe says every path exists, isolating ordering logic.</summary>
    private RecentWorkspacesStore NewStore(int max = 10) =>
        new(_dir, max, folderExists: _ => true);

    [Fact]
    public void Newest_is_first()
    {
        RecentWorkspacesStore recent = NewStore();
        recent.Add(@"C:\one");
        recent.Add(@"C:\two");
        recent.Add(@"C:\three");

        Assert.Equal(
            new[] { @"C:\three", @"C:\two", @"C:\one" },
            recent.Items.Select(r => r.Path).ToArray());
    }

    [Fact]
    public void Re_adding_moves_an_entry_to_the_front_without_duplicating()
    {
        RecentWorkspacesStore recent = NewStore();
        recent.Add(@"C:\one");
        recent.Add(@"C:\two");
        recent.Add(@"C:\one");   // re-open the older one

        Assert.Equal(2, recent.Items.Count);
        Assert.Equal(@"C:\one", recent.Items[0].Path);
    }

    [Fact]
    public void De_duplication_is_case_insensitive()
    {
        RecentWorkspacesStore recent = NewStore();
        recent.Add(@"C:\Project");
        recent.Add(@"c:\project");

        Assert.Single(recent.Items);
    }

    [Fact]
    public void The_list_is_capped_at_the_configured_maximum()
    {
        RecentWorkspacesStore recent = NewStore(max: 3);
        recent.Add(@"C:\a");
        recent.Add(@"C:\b");
        recent.Add(@"C:\c");
        recent.Add(@"C:\d");   // pushes the oldest (a) out

        Assert.Equal(3, recent.Items.Count);
        Assert.DoesNotContain(recent.Items, r => r.Path == @"C:\a");
        Assert.Equal(@"C:\d", recent.Items[0].Path);
    }

    [Fact]
    public void Entries_pointing_at_missing_folders_are_dropped()
    {
        string exists = Path.Combine(_dir, "here");
        Directory.CreateDirectory(exists);
        string missing = Path.Combine(_dir, "gone");

        // Real existence probe: only 'here' is on disk.
        var recent = new RecentWorkspacesStore(_dir);
        recent.Add(missing);   // folder does not exist -> pruned immediately
        recent.Add(exists);

        Assert.Single(recent.Items);
        Assert.Equal(exists, recent.Items[0].Path, ignoreCase: true);
    }

    [Fact]
    public void The_list_survives_a_restart_by_reloading_from_disk()
    {
        NewStore().Add(@"C:\one");
        NewStore().Add(@"C:\two");

        // A fresh store over the same directory reloads what was persisted.
        RecentWorkspacesStore reloaded = NewStore();

        Assert.Equal(new[] { @"C:\two", @"C:\one" }, reloaded.Items.Select(r => r.Path).ToArray());
    }

    [Fact]
    public void A_corrupt_recent_file_is_ignored_and_starts_empty()
    {
        File.WriteAllText(Path.Combine(_dir, "recent-workspaces.json"), "not json at all");

        RecentWorkspacesStore recent = NewStore();

        Assert.Empty(recent.Items);
    }

    [Fact]
    public void Adding_raises_the_changed_event()
    {
        RecentWorkspacesStore recent = NewStore();
        int changes = 0;
        recent.Changed += (_, _) => changes++;

        recent.Add(@"C:\one");

        Assert.Equal(1, changes);
    }
}
