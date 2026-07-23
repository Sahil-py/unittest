using CanDoIt.TestStudio.Core;

namespace CanDoIt.TestStudio.Services;

/// <summary>Default <see cref="IStatusService"/>: one string, observed by the status bar.</summary>
public sealed class StatusService : IStatusService
{
    /// <inheritdoc />
    public string Text { get; private set; } = "No project open";

    /// <inheritdoc />
    public event EventHandler? Changed;

    /// <inheritdoc />
    public void Set(string text)
    {
        string value = text ?? string.Empty;
        if (value == Text)
        {
            return;
        }

        Text = value;
        Changed?.Invoke(this, EventArgs.Empty);
    }
}
