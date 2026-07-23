using System.Windows.Input;

namespace CanDoIt.TestStudio.Core.Commands;

/// <summary>
/// One application command: its identity, how it is presented, and what it does.
/// </summary>
/// <remarks>
/// <para>
/// WHY <see cref="ICommand"/> APPEARS IN CORE. It lives in System.ObjectModel in modern
/// .NET, not in WPF, so Core can express "an invokable action with an enabled state"
/// without acquiring a UI dependency. Core stays plain net8.0 and the architecture test
/// still passes.
/// </para>
/// <para>
/// Commands are always REGISTERED, even when unavailable. Stage 5 §12 requires that an
/// unavailable capability states WHY rather than vanishing; a command that disappears
/// cannot explain itself, and users cannot discover a feature that is not there.
/// </para>
/// </remarks>
public interface IAppCommand
{
    /// <summary>Stable identity, from <see cref="AppCommandId"/>.</summary>
    string Id { get; }

    /// <summary>Human-readable label, in approved terminology (Commandment 16).</summary>
    string Text { get; }

    /// <summary>Display form of the shortcut, e.g. "Ctrl+O". Empty when unbound.</summary>
    string Gesture { get; }

    /// <summary>
    /// Tooltip text. For an unavailable command this states WHY it is unavailable; empty for
    /// an ordinary available command.
    /// </summary>
    /// <remarks>
    /// This is what turns a disabled command from a dead control into an explained one
    /// (Stage 5 §12 / the stabilization rule "nothing may silently do nothing"). The view
    /// shows it as a tooltip, including on the disabled control.
    /// </remarks>
    string Description { get; }

    /// <summary>The action itself, including its enabled state.</summary>
    ICommand Command { get; }
}
