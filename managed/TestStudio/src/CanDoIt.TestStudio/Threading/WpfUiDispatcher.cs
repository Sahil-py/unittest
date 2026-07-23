using System.Windows.Threading;
using CanDoIt.TestStudio.Core.Threading;

namespace CanDoIt.TestStudio.Threading;

/// <summary>WPF implementation of <see cref="IUiDispatcher"/>.</summary>
/// <remarks>
/// The only place in the application that touches <see cref="Dispatcher"/>. Everything
/// above it depends on the Core abstraction, which is what allows ViewModels to marshal to
/// the UI thread while remaining in a net8.0 assembly that cannot reference WPF at all.
/// </remarks>
public sealed class WpfUiDispatcher : IUiDispatcher
{
    private readonly Dispatcher _dispatcher;

    /// <summary>Creates a dispatcher wrapper.</summary>
    /// <param name="dispatcher">The UI thread's dispatcher.</param>
    public WpfUiDispatcher(Dispatcher dispatcher) =>
        _dispatcher = dispatcher ?? throw new ArgumentNullException(nameof(dispatcher));

    /// <inheritdoc />
    public bool IsOnUiThread => _dispatcher.CheckAccess();

    /// <inheritdoc />
    /// <remarks>
    /// BeginInvoke, never Invoke. Stage 7 (N4): a synchronous dispatch from a background
    /// thread deadlocks whenever the UI thread is waiting on that same work. Background
    /// priority is deliberate too - log lines and progress must never preempt input.
    /// </remarks>
    public void Post(Action action)
    {
        ArgumentNullException.ThrowIfNull(action);
        _dispatcher.BeginInvoke(action, DispatcherPriority.Background);
    }
}
