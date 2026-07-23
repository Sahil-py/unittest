namespace CanDoIt.TestStudio.Core.Threading;

/// <summary>
/// Marshals work onto the user-interface thread.
/// </summary>
/// <remarks>
/// <para>
/// WHY THIS ABSTRACTION EXISTS. Commandment 1 forbids a ViewModel from referencing WPF, and
/// the ViewModels project targets net8.0 so <c>Dispatcher</c> is not even reachable. But
/// ViewModels legitimately receive data from background threads - log lines, progress, run
/// results - and observable collections must be mutated on the UI thread. This interface is
/// the seam: ViewModels depend on the CAPABILITY to marshal, not on WPF's implementation of
/// it, and unit tests substitute an inline version that runs the callback immediately.
/// </para>
/// <para>
/// <see cref="Post"/> is asynchronous BY DESIGN and there is deliberately no synchronous
/// Send. Stage 7 (N4) identified synchronous marshalling from a background callback as a
/// deadlock: if the UI thread is waiting on that background work, a blocking dispatch can
/// never complete. Not offering the dangerous operation is stronger than documenting it.
/// </para>
/// </remarks>
public interface IUiDispatcher
{
    /// <summary>Queues <paramref name="action"/> to run on the UI thread and returns immediately.</summary>
    void Post(Action action);

    /// <summary>Whether the calling thread is the UI thread.</summary>
    bool IsOnUiThread { get; }
}
