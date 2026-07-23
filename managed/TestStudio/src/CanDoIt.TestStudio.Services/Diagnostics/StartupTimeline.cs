using System.Diagnostics;
using CanDoIt.TestStudio.Core.Diagnostics;

namespace CanDoIt.TestStudio.Services.Diagnostics;

/// <summary>Default <see cref="IStartupTimeline"/>, backed by a monotonic stopwatch.</summary>
/// <remarks>
/// Uses Stopwatch rather than DateTime because only the ELAPSED interval matters and
/// wall-clock time can step backwards (NTP correction, DST), which would produce negative
/// startup phases and a very confusing bug report.
/// </remarks>
public sealed class StartupTimeline : IStartupTimeline
{
    private readonly Stopwatch _stopwatch = Stopwatch.StartNew();
    private readonly List<StartupMark> _marks = [];
    // Plain object, not System.Threading.Lock: that type is .NET 9 and this targets net8.0.
    private readonly object _gate = new();

    /// <inheritdoc />
    public void Mark(string name)
    {
        lock (_gate)
        {
            _marks.Add(new StartupMark(name, _stopwatch.Elapsed));
        }
    }

    /// <inheritdoc />
    public IReadOnlyList<StartupMark> Marks
    {
        get { lock (_gate) { return _marks.ToArray(); } }
    }

    /// <inheritdoc />
    public TimeSpan Total => _stopwatch.Elapsed;
}
