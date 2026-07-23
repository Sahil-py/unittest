using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Engine;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies operation tracing: bounding, notification, persistence and resilience.</summary>
public sealed class OperationLogTests : IDisposable
{
    private readonly string _dir =
        Path.Combine(Path.GetTempPath(), "candoit-oplog-" + Guid.NewGuid().ToString("N"));

    public void Dispose()
    {
        if (Directory.Exists(_dir))
        {
            Directory.Delete(_dir, recursive: true);
        }
    }

    private static EngineOperationRecord Record(string operation, EngineOutcome outcome = EngineOutcome.Ok) =>
        new(DateTimeOffset.Now, Guid.NewGuid(), operation, string.Empty,
            TimeSpan.FromMilliseconds(3), outcome, string.Empty, "1.9");

    [Fact]
    public void Records_are_kept_in_order()
    {
        var log = new OperationLog();

        log.Record(Record("a"));
        log.Record(Record("b"));

        Assert.Equal(["a", "b"], log.Recent.Select(r => r.Operation).ToArray());
    }

    [Fact]
    public void The_in_memory_buffer_is_bounded_and_drops_the_oldest()
    {
        var log = new OperationLog();

        // Comfortably past the 500-record capacity: a long session must not grow without bound.
        for (int i = 0; i < 600; i++)
        {
            log.Record(Record($"op{i}"));
        }

        IReadOnlyList<EngineOperationRecord> recent = log.Recent;
        Assert.Equal(500, recent.Count);
        Assert.Equal("op100", recent[0].Operation);    // the first 100 were dropped
        Assert.Equal("op599", recent[^1].Operation);
    }

    [Fact]
    public void Recording_raises_the_event()
    {
        var log = new OperationLog();
        EngineOperationRecord? seen = null;
        log.Recorded += (_, r) => seen = r;

        log.Record(Record("engine.describe"));

        Assert.NotNull(seen);
        Assert.Equal("engine.describe", seen!.Value.Operation);
    }

    [Fact]
    public void Records_are_appended_to_a_session_file()
    {
        var log = new OperationLog(_dir);

        log.Record(Record("engine.profiles"));
        log.Record(Record("engine.backends", EngineOutcome.Failed));

        string path = Path.Combine(_dir, "engine-operations.log");
        Assert.True(File.Exists(path));

        string contents = File.ReadAllText(path);
        Assert.Contains("=== session", contents);      // one header per run
        Assert.Contains("engine.profiles", contents);
        Assert.Contains("Failed", contents);
        Assert.Contains("abi=1.9", contents);
    }

    [Fact]
    public void An_unwritable_directory_degrades_to_memory_only_without_throwing()
    {
        // A path that cannot be created: the log must never break the operation it records.
        string impossible = Path.Combine(_dir, "file.txt", "nested");
        File.WriteAllText(Path.Combine(CreateDir(), "file.txt"), "x");

        var log = new OperationLog(impossible);
        log.Record(Record("engine.describe"));

        Assert.Single(log.Recent);
    }

    [Fact]
    public void Concurrent_recording_is_safe()
    {
        var log = new OperationLog();

        Parallel.For(0, 200, i => log.Record(Record($"op{i}")));

        Assert.Equal(200, log.Recent.Count);
    }

    [Fact]
    public void The_formatted_line_carries_the_facts_needed_to_diagnose()
    {
        EngineOperationRecord record = Record("engine.describe", EngineOutcome.Failed);
        string line = OperationLog.Format(record);

        Assert.Contains(record.CorrelationId.ToString("N"), line);
        Assert.Contains("engine.describe", line);
        Assert.Contains("Failed", line);
        Assert.Contains("ms", line);
    }

    private string CreateDir()
    {
        Directory.CreateDirectory(_dir);
        return _dir;
    }
}
