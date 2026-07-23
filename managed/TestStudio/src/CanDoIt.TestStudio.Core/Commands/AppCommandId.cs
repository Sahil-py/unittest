namespace CanDoIt.TestStudio.Core.Commands;

/// <summary>
/// The identifier of every application command.
/// </summary>
/// <remarks>
/// Stage 5.1 §6 requires ONE definition per command, shared by menu, toolbar, palette,
/// context menu and shortcut - so that enabled-state is computed once and the same action
/// cannot drift between surfaces. Identifiers are the join between those surfaces, so they
/// are declared here rather than typed as literals at each use site: a misspelled literal
/// silently produces a dead menu item, whereas a missing constant does not compile.
/// </remarks>
public static class AppCommandId
{
    public const string NewProject = "project.new";
    public const string OpenProject = "project.open";
    public const string OpenFolder = "workspace.openFolder";
    public const string OpenRecentFolder = "workspace.openRecentFolder";
    public const string OpenSampleProject = "project.openSample";
    public const string OpenRecentProject = "project.openRecent";
    public const string SaveProject = "project.save";
    public const string CloseProject = "project.close";
    public const string ConfigureToolchain = "project.configureToolchain";
    public const string Exit = "app.exit";

    /// <summary>Generate tests for whatever is SELECTED - project, file or function.</summary>
    public const string GenerateTests = "tests.generate";

    /// <summary>Run the selected node's generated tests.</summary>
    public const string RunTests = "tests.run";

    /// <summary>Record the current behaviour as the expected baseline.</summary>
    public const string RecordBaseline = "tests.baseline";

    public const string Run = "run.start";
    public const string Stop = "run.stop";

    public const string NavigateBack = "nav.back";
    public const string NavigateForward = "nav.forward";

    public const string ToggleTheme = "view.toggleTheme";
    public const string ResetLayout = "view.resetLayout";
    public const string ApplyWorkspace = "view.applyWorkspace";
    public const string TogglePane = "view.togglePane";
}
