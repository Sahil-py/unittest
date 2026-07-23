using CanDoIt.TestStudio.Core.Output;
using Microsoft.Extensions.Logging;

namespace CanDoIt.TestStudio.Logging;

/// <summary>
/// Routes <see cref="ILogger"/> output into the Output tool window.
/// </summary>
/// <remarks>
/// <para>
/// The "Output window integration point" the brief asks for, implemented as a normal
/// logging provider so that nothing is hard-coded: the sink is registered through
/// <c>ILoggingBuilder</c> alongside Debug or any file provider, and removing it is a
/// one-line configuration change rather than a code change.
/// </para>
/// <para>
/// The provider holds the sink DIRECTLY rather than subscribing to it. Stage 7 (W1)
/// identified subscriptions from long-lived infrastructure to shorter-lived ViewModels as
/// the primary WPF leak; a direct reference in that direction has no subscription to leak,
/// and the sink is a singleton that outlives the provider anyway.
/// </para>
/// </remarks>
public sealed class OutputSinkLoggerProvider : ILoggerProvider
{
    private readonly IOutputSink _sink;

    /// <summary>Creates the provider.</summary>
    /// <param name="sink">Destination for formatted log lines.</param>
    public OutputSinkLoggerProvider(IOutputSink sink) =>
        _sink = sink ?? throw new ArgumentNullException(nameof(sink));

    /// <inheritdoc />
    public ILogger CreateLogger(string categoryName) => new SinkLogger(_sink, categoryName);

    /// <inheritdoc />
    public void Dispose()
    {
        // Nothing owned: the sink is the Output pane, whose lifetime belongs to the shell.
    }

    private sealed class SinkLogger(IOutputSink sink, string category) : ILogger
    {
        public IDisposable? BeginScope<TState>(TState state) where TState : notnull => null;

        public bool IsEnabled(LogLevel logLevel) => logLevel != LogLevel.None;

        public void Log<TState>(
            LogLevel logLevel,
            EventId eventId,
            TState state,
            Exception? exception,
            Func<TState, Exception?, string> formatter)
        {
            if (!IsEnabled(logLevel))
            {
                return;
            }

            ArgumentNullException.ThrowIfNull(formatter);

            string message = formatter(state, exception);
            if (exception is not null)
            {
                message = $"{message} — {exception.GetType().Name}: {exception.Message}";
            }

            sink.Write(ToSeverity(logLevel), category, message);
        }

        /// <summary>
        /// Maps log levels onto the pane's severities.
        /// </summary>
        /// <remarks>
        /// Critical collapses into Error because the Output pane shows severity as a glyph
        /// and Stage 5.1 §5 fixes one glyph per concept. A fifth severity would need a
        /// sixth glyph and a design-system change, which a logging detail does not justify.
        /// </remarks>
        private static OutputSeverity ToSeverity(LogLevel level) => level switch
        {
            LogLevel.Trace or LogLevel.Debug => OutputSeverity.Trace,
            LogLevel.Information => OutputSeverity.Information,
            LogLevel.Warning => OutputSeverity.Warning,
            _ => OutputSeverity.Error
        };
    }
}
