namespace CanDoIt.TestStudio.Core.Commands;

/// <summary>
/// The single place every command is defined and found.
/// </summary>
/// <remarks>
/// This is what makes the Command Palette possible without a second list: the palette
/// enumerates the registry, so a command becomes discoverable the moment it is registered
/// and cannot be present in a menu but missing from search (Stage 5 §3).
/// </remarks>
public interface ICommandRegistry
{
    /// <summary>Every registered command, in registration order.</summary>
    IReadOnlyList<IAppCommand> All { get; }

    /// <summary>Registers a command.</summary>
    /// <exception cref="InvalidOperationException">
    /// Thrown when <paramref name="command"/>'s id is already registered. Duplicate
    /// registration means two implementations of one action - exactly the divergence this
    /// registry exists to prevent - so it fails loudly rather than silently keeping one.
    /// </exception>
    void Register(IAppCommand command);

    /// <summary>Finds a command by id, or null when it is not registered.</summary>
    IAppCommand? Find(string id);
}
