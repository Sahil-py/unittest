using CanDoIt.TestStudio.Core.Projects;
using CanDoIt.TestStudio.Core.Snapshot;
using CanDoIt.TestStudio.Services.Projects;
using CanDoIt.TestStudio.Services.Settings;
using CanDoIt.TestStudio.Services.Snapshot;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies the project service: open/close, Recent list, and non-destructive failure.</summary>
public sealed class ProjectServiceTests : IDisposable
{
    private readonly string _directory =
        Path.Combine(Path.GetTempPath(), "candoit-proj-" + Guid.NewGuid().ToString("N"));

    private ProjectService NewService(IProjectSnapshotSource source)
    {
        var settings = new SettingsService(_directory);
        settings.Load();
        return new ProjectService(source, settings);
    }

    public void Dispose()
    {
        if (Directory.Exists(_directory))
        {
            Directory.Delete(_directory, recursive: true);
        }
    }

    [Fact]
    public async Task Successful_open_sets_current_and_raises_changed()
    {
        ProjectService service = NewService(new SyntheticProjectSnapshotSource(1, 1, 1, 1));
        int changes = 0;
        service.CurrentChanged += (_, _) => changes++;

        SnapshotResult result = await service.OpenAsync("p.cdiproj", null, CancellationToken.None);

        Assert.True(result.IsSuccess);
        Assert.NotNull(service.Current);
        Assert.Equal(1, changes);
    }

    [Fact]
    public async Task Failed_open_is_non_destructive()
    {
        // Open a good project, then attempt a failing one; the good one must survive.
        ProjectService service = NewService(new SnapshotSourceRouter(
            new EngineProjectSnapshotSource(false),
            new SyntheticProjectSnapshotSource(1, 1, 1, 1)));

        await service.OpenAsync(SnapshotSourceRouter.SamplePath, null, CancellationToken.None);
        ProjectSnapshot? afterGood = service.Current;

        SnapshotResult failed = await service.OpenAsync("real.cdiproj", null, CancellationToken.None);

        Assert.False(failed.IsSuccess);
        Assert.Same(afterGood, service.Current);   // unchanged by the failed open
    }

    [Fact]
    public async Task Open_promotes_to_recent_most_recent_first_deduplicated()
    {
        ProjectService service = NewService(new SyntheticProjectSnapshotSource(1, 1, 1, 1));

        await service.OpenAsync("a.cdiproj", null, CancellationToken.None);
        await service.OpenAsync("b.cdiproj", null, CancellationToken.None);
        await service.OpenAsync("a.cdiproj", null, CancellationToken.None);   // re-open a

        // a is now most-recent and appears once, not twice.
        Assert.Equal(2, service.Recent.Count);
        Assert.Equal("a", service.Recent[0].Name);
        Assert.Equal("b", service.Recent[1].Name);
    }

    [Fact]
    public async Task Recent_is_capped()
    {
        ProjectService service = NewService(new SyntheticProjectSnapshotSource(1, 1, 1, 1));

        for (int i = 0; i < ProjectService.MaxRecent + 5; i++)
        {
            await service.OpenAsync($"p{i}.cdiproj", null, CancellationToken.None);
        }

        Assert.Equal(ProjectService.MaxRecent, service.Recent.Count);
    }

    [Fact]
    public async Task Close_clears_current_and_raises_changed()
    {
        ProjectService service = NewService(new SyntheticProjectSnapshotSource(1, 1, 1, 1));
        await service.OpenAsync("p.cdiproj", null, CancellationToken.None);

        int changesAfterOpen = 0;
        service.CurrentChanged += (_, _) => changesAfterOpen++;
        service.Close();

        Assert.Null(service.Current);
        Assert.Equal(1, changesAfterOpen);
    }

    [Fact]
    public void Close_with_no_project_is_a_no_op()
    {
        ProjectService service = NewService(new SyntheticProjectSnapshotSource(1, 1, 1, 1));
        bool raised = false;
        service.CurrentChanged += (_, _) => raised = true;

        service.Close();

        Assert.False(raised);   // nothing to close, nothing to announce
    }
}
