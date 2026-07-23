using System.Globalization;
using CanDoIt.TestStudio.Core.Engine;

namespace CanDoIt.TestStudio.Engine;

/// <summary>
/// Records every engine crossing: bounded in memory for a live console, appended to a session
/// file for support and evidence.
/// </summary>
/// <remarks>
/// <para>
/// Thread-safe because the gateway writes from its engine thread while the UI reads. Writes are
/// best-effort: a log that cannot be persisted must never break the operation it was recording.
/// </para>
/// <para>
/// The in-memory buffer is BOUNDED. An unbounded trace of a long session is a slow memory leak,
/// and the recent history is what diagnosis actually needs; the file keeps the rest.
/// </para>
/// </remarks>
public sealed class OperationLog : IOperationLog
{
    /// <summary>How many records the live console keeps. Older ones survive only in the file.</summary>
    private const int Capacity = 500;

    private readonly object _gate = new();
    private readonly Queue<EngineOperationRecord> _recent = new(Capacity);
    private readonly string? _filePath;

    /// <summary>Creates a log that keeps history in memory only.</summary>
    public OperationLog()
    {
    }

    /// <summary>Creates a log that also appends to <c>engine-operations.log</c> in a directory.</summary>
    public OperationLog(string directory)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(directory);
        _filePath = Path.Combine(directory, "engine-operations.log");

        try
        {
            Directory.CreateDirectory(directory);

            // One header per session, so a support file shows where each run begins.
            File.AppendAllText(_filePath,
                $"=== session {DateTimeOffset.Now:yyyy-MM-dd HH:mm:ss} ==={Environment.NewLine}");
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            _filePath = null;   // memory-only; never fatal
        }
    }

    /// <inheritdoc />
    public event EventHandler<EngineOperationRecord>? Recorded;

    /// <inheritdoc />
    public IReadOnlyList<EngineOperationRecord> Recent
    {
        get
        {
            lock (_gate)
            {
                return _recent.ToArray();
            }
        }
    }

    /// <inheritdoc />
    public void Record(EngineOperationRecord record)
    {
        lock (_gate)
        {
            if (_recent.Count == Capacity)
            {
                _recent.Dequeue();
            }

            _recent.Enqueue(record);
        }

        Append(record);

        // Raised outside the lock: a handler must never be able to deadlock the engine thread.
        Recorded?.Invoke(this, record);
    }

    private void Append(EngineOperationRecord record)
    {
        if (_filePath is null)
        {
            return;
        }

        try
        {
            File.AppendAllText(_filePath, Format(record) + Environment.NewLine);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
        }
    }

    /// <summary>One line per operation, stable and greppable.</summary>
    internal static string Format(EngineOperationRecord r) => string.Create(
        CultureInfo.InvariantCulture,
        $"{r.Timestamp:HH:mm:ss.fff} {r.CorrelationId:N} {r.Operation} " +
        $"[{r.Parameters}] {r.Duration.TotalMilliseconds:F1}ms {r.Outcome} abi={r.AbiVersion} {r.Message}");
}
