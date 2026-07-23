using System.Windows.Input;
using CanDoIt.TestStudio.Core.Commands;

namespace CanDoIt.TestStudio.ViewModels.Commands;

/// <summary>Default <see cref="IAppCommand"/>: identity and presentation over an <see cref="ICommand"/>.</summary>
/// <remarks>
/// Deliberately a thin record-like wrapper rather than a base class to inherit from.
/// Composition keeps the ACTION (an ICommand, usually a RelayCommand) separate from its
/// PRESENTATION (label, gesture), so the same action can be re-labelled - or localised -
/// without touching the logic, and the logic can be tested without constructing a command
/// registry entry.
/// </remarks>
public sealed class AppCommand : IAppCommand
{
    /// <summary>Creates a command.</summary>
    /// <param name="id">Stable identity from <see cref="AppCommandId"/>.</param>
    /// <param name="text">Label, in approved terminology.</param>
    /// <param name="command">The action and its enabled state.</param>
    /// <param name="gesture">Display form of the shortcut, e.g. "Ctrl+O".</param>
    /// <param name="description">Tooltip; for an unavailable command, why it is unavailable.</param>
    public AppCommand(string id, string text, ICommand command, string gesture = "", string description = "")
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(id);
        ArgumentException.ThrowIfNullOrWhiteSpace(text);

        Id = id;
        Text = text;
        Command = command ?? throw new ArgumentNullException(nameof(command));
        Gesture = gesture;
        Description = description;
    }

    /// <inheritdoc />
    public string Id { get; }

    /// <inheritdoc />
    public string Text { get; }

    /// <inheritdoc />
    public string Gesture { get; }

    /// <inheritdoc />
    public string Description { get; }

    /// <inheritdoc />
    public ICommand Command { get; }
}
