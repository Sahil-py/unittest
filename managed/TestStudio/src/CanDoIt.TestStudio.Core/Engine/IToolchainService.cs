namespace CanDoIt.TestStudio.Core.Engine;

/// <summary>
/// Holds the toolchain configuration for the open project, and persists it with the project.
/// </summary>
/// <remarks>
/// ONE owner of the configuration, observed by everyone who needs it (the generation coordinator,
/// the configuration dialog). The configuration is a project property - it travels with the code
/// under test, not with the app - so it is loaded when a workspace opens and saved when it changes.
/// A run reads whatever is <see cref="Current"/> here, so there is never a second copy to disagree.
/// </remarks>
public interface IToolchainService
{
    /// <summary>The configuration for the open project, or <see cref="ToolchainConfiguration.None"/>.</summary>
    ToolchainConfiguration Current { get; }

    /// <summary>Replaces the configuration and persists it with the open project.</summary>
    void Set(ToolchainConfiguration configuration);

    /// <summary>Raised after <see cref="Current"/> changes (a new project opened, or an edit).</summary>
    event EventHandler? Changed;
}
