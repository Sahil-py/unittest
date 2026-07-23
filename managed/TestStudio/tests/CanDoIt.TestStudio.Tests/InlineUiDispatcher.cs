using CanDoIt.TestStudio.Core.Threading;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// A dispatcher that runs work immediately on the calling thread.
/// </summary>
/// <remarks>
/// This is the whole point of the <see cref="IUiDispatcher"/> abstraction: ViewModel logic
/// that marshals to the UI thread becomes testable with no WPF, no STA thread, and no real
/// dispatcher. It reports itself as being on the UI thread so the "append inline" fast path
/// is exercised.
/// </remarks>
internal sealed class InlineUiDispatcher : IUiDispatcher
{
    public bool IsOnUiThread => true;

    public void Post(Action action) => action();
}
