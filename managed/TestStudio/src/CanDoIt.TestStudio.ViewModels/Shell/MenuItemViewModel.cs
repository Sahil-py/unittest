using CanDoIt.TestStudio.Core.Commands;

namespace CanDoIt.TestStudio.ViewModels.Shell;

/// <summary>One entry in the main menu: either a command, a separator, or a submenu.</summary>
/// <remarks>
/// <para>
/// The menu is DATA, not markup. Stage 5.1 §6 requires one definition per command shared by
/// every surface; if menu items were declared in XAML with their own Click handlers, the
/// menu would become a second definition that drifts from the registry - which is precisely
/// how "the toolbar button is greyed out but the menu item is not" bugs appear.
/// </para>
/// <para>
/// Stage 5 also caps the menu at two levels. This type permits nesting because a submenu is
/// occasionally right, but a third level is a review failure, not a modelling one.
/// </para>
/// </remarks>
public sealed class MenuItemViewModel
{
    private MenuItemViewModel(string header, IAppCommand? command, bool isSeparator, bool isEnabled)
    {
        Header = header;
        Command = command;
        IsSeparator = isSeparator;
        IsEnabled = isEnabled;
    }

    /// <summary>Display text. Empty for separators.</summary>
    public string Header { get; }

    /// <summary>The bound command, or null for separators, submenu headers and placeholders.</summary>
    public IAppCommand? Command { get; }

    /// <summary>Whether this entry renders as a separator line.</summary>
    public bool IsSeparator { get; }

    /// <summary>
    /// Whether the entry is interactive.
    /// </summary>
    /// <remarks>
    /// A placeholder (see <see cref="Placeholder"/>) is disabled: it names a capability that
    /// is not yet available, which Stage 5 §12 requires be shown WITH a reason rather than
    /// hidden. A disabled, self-explaining entry is honest; an absent one hides that the
    /// feature is planned, and an enabled one that does nothing is the "fake feature" this
    /// project has rejected throughout.
    /// </remarks>
    public bool IsEnabled { get; }

    /// <summary>Child entries. Empty for leaf items.</summary>
    public IReadOnlyList<MenuItemViewModel> Children { get; private init; } = [];

    /// <summary>Parameter passed to the command when invoked. Used for Recent items (the path).</summary>
    public object? CommandParameter { get; private init; }

    /// <summary>
    /// The pane whose visibility this entry toggles, or null for ordinary entries.
    /// </summary>
    /// <remarks>
    /// When set, the entry renders as a CHECKABLE item whose check state is bound two-way to
    /// the pane's <c>IsVisible</c>. That is how the View menu both reflects and controls pane
    /// visibility: closing a pane only hides it, and re-checking it here brings it back - the
    /// requirement that hidden panes reappear through the View menu, not through code.
    /// </remarks>
    public Panes.ToolPaneViewModel? Pane { get; private init; }

    /// <summary>Creates a leaf item bound to a command.</summary>
    public static MenuItemViewModel ForCommand(IAppCommand command) =>
        new(command.Text, command, isSeparator: false, isEnabled: true);

    /// <summary>
    /// Creates a leaf item bound to <paramref name="command"/> with a fixed header and
    /// parameter - used for a Recent entry, where the header is the project name and the
    /// parameter is its path.
    /// </summary>
    public static MenuItemViewModel ForParameterizedCommand(
        string header, IAppCommand command, object parameter) =>
        new(header, command, isSeparator: false, isEnabled: true) { CommandParameter = parameter };

    /// <summary>Creates a submenu.</summary>
    public static MenuItemViewModel Submenu(string header, params MenuItemViewModel[] children) =>
        new(header, command: null, isSeparator: false, isEnabled: true) { Children = children };

    /// <summary>Creates a separator.</summary>
    public static MenuItemViewModel Separator() =>
        new(string.Empty, command: null, isSeparator: true, isEnabled: true);

    /// <summary>
    /// Creates a checkable entry that shows and hides <paramref name="pane"/>.
    /// </summary>
    public static MenuItemViewModel ForPaneVisibility(Panes.ToolPaneViewModel pane, IAppCommand toggle) =>
        new(pane.Title, toggle, isSeparator: false, isEnabled: true)
        {
            Pane = pane,
            CommandParameter = pane
        };

    /// <summary>
    /// Creates a disabled, non-interactive caption - a named-but-unavailable entry.
    /// </summary>
    /// <remarks>
    /// Used for command groups (Tools, Help) whose actions do not exist yet. It carries no
    /// command and is disabled, so it advertises a coming capability without pretending to
    /// perform one.
    /// </remarks>
    public static MenuItemViewModel Placeholder(string header) =>
        new(header, command: null, isSeparator: false, isEnabled: false);
}
