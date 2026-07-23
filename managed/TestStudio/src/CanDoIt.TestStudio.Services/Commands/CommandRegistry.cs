using CanDoIt.TestStudio.Core.Commands;

namespace CanDoIt.TestStudio.Services.Commands;

/// <summary>Default <see cref="ICommandRegistry"/>: an ordered list with an id index.</summary>
/// <remarks>
/// Registration order is preserved because menus and the Command Palette present commands
/// in a deliberate order, and a dictionary's enumeration order is not something to build a
/// user interface on. The dictionary exists only for lookup.
/// </remarks>
public sealed class CommandRegistry : ICommandRegistry
{
    private readonly List<IAppCommand> _ordered = [];
    private readonly Dictionary<string, IAppCommand> _byId = new(StringComparer.Ordinal);

    /// <inheritdoc />
    public IReadOnlyList<IAppCommand> All => _ordered;

    /// <inheritdoc />
    public void Register(IAppCommand command)
    {
        ArgumentNullException.ThrowIfNull(command);

        if (!_byId.TryAdd(command.Id, command))
        {
            throw new InvalidOperationException(
                $"Command '{command.Id}' is already registered. Stage 5.1 §6 requires one " +
                "definition per command so that every surface shares its enabled state.");
        }

        _ordered.Add(command);
    }

    /// <inheritdoc />
    public IAppCommand? Find(string id) =>
        id is not null && _byId.TryGetValue(id, out IAppCommand? command) ? command : null;
}
