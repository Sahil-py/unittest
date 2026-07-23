using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.Core.Workspace;
using CanDoIt.TestStudio.Services.Engine;
using CanDoIt.TestStudio.ViewModels;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// The declared toolchain must reach the engine at generation time - that is the whole point of
/// configuring it. These prove the managed path carries the compiler, defines and flags into the
/// generate request, and that the configuration persists with the project.
/// </summary>
public sealed class ToolchainConfigTests
{
    // A gateway that records the last generate request instead of reaching the engine.
    private sealed class RecordingGateway : IEngineGateway
    {
        public GenerateTestsRequest? LastRequest { get; private set; }

        public Task<EngineResult<TestGenerationResult>> GenerateTestsAsync(
            GenerateTestsRequest r, CancellationToken ct)
        {
            LastRequest = r;
            var value = new TestGenerationResult(r.CutName, []);
            return Task.FromResult(EngineResult<TestGenerationResult>.Ok(value, Guid.NewGuid(), TimeSpan.Zero));
        }

        public Task<EngineResult<EngineDescription>> DescribeAsync(CancellationToken ct) => throw new NotSupportedException();
        public Task<EngineResult<IReadOnlyList<CompilerProfileRef>>> GetProfilesAsync(CancellationToken ct) => throw new NotSupportedException();
        public Task<EngineResult<IReadOnlyList<ExecutionBackendRef>>> GetBackendsAsync(CancellationToken ct) => throw new NotSupportedException();
        public Task<EngineResult<Core.Abi.AnalysisReport>> AnalyzeAsync(AnalysisRequest r, CancellationToken ct) => throw new NotSupportedException();
        public Task<EngineResult<TestRunResult>> RunTestsAsync(RunTestsRequest r, CancellationToken ct) => throw new NotSupportedException();
        public Task<EngineResult<BaselineResult>> RecordBaselineAsync(RecordBaselineRequest r, CancellationToken ct) => throw new NotSupportedException();
        public Task<EngineResult<CoverageMap>> GetCoverageAsync(string cutName, CancellationToken ct) => throw new NotSupportedException();
        public Task<EngineResult<CoverageMap>> GetTestCoverageAsync(string cutName, int testIndex, CancellationToken ct) => throw new NotSupportedException();
    }

    [Fact]
    public async Task The_declared_toolchain_reaches_the_generate_request()
    {
        var gateway = new RecordingGateway();
        var operations = new TestOperations(gateway, new GeneratedTestStore(), new StatusService());

        var config = new ToolchainConfiguration(
            CompilerId: "gcc",
            CompilerPath: @"C:\mingw\bin\gcc.exe",
            IncludeDirs: ["src", "include"],
            Defines: ["NDEBUG", "VERSION=3"],
            Flags: ["-std=c11"]);

        await operations.GenerateAsync(@"C:\src\unit.c", "classify", config);

        Assert.NotNull(gateway.LastRequest);
        GenerateTestsRequest req = gateway.LastRequest!;
        Assert.NotNull(req.Toolchain);
        Assert.Equal("gcc", req.Toolchain!.CompilerId);
        Assert.Equal(@"C:\mingw\bin\gcc.exe", req.Toolchain.CompilerPath);
        Assert.Equal(["NDEBUG", "VERSION=3"], req.Toolchain.Defines);
        Assert.Equal(["-std=c11"], req.Toolchain.Flags);
        // Include dirs ride on the request itself, as the engine's #include resolver needs them.
        Assert.Equal(["src", "include"], req.IncludeDirs);
    }

    [Fact]
    public void The_configuration_persists_with_the_project_and_reloads()
    {
        string root = Path.Combine(Path.GetTempPath(), "cdi_toolchain_" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            var workspace = new FakeWorkspaceService();
            var ws = new Workspace("proj", root, WorkspaceItem.Folder("proj", root, []));
            workspace.SetCurrent(ws);   // pretend this workspace is open

            var config = new ToolchainConfiguration("gcc", "", ["include"], ["FOO=1"], ["-O2"]);

            // Save through one service instance...
            using (var writer = new ToolchainService(workspace))
            {
                writer.Set(config);
            }

            // ...and a FRESH service, opening the same workspace, must reload it. Configuration is a
            // project property: it has to survive a restart, or every session reconfigures the tool.
            using var reader = new ToolchainService(workspace);
            Assert.Equal("gcc", reader.Current.CompilerId);
            Assert.Equal(["include"], reader.Current.IncludeDirs);
            Assert.Equal(["FOO=1"], reader.Current.Defines);
            Assert.Equal(["-O2"], reader.Current.Flags);
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }

    [Fact]
    public void Saving_the_dialog_commits_the_chosen_compiler_and_lists()
    {
        var toolchain = new FakeToolchainService();
        var vm = new ToolchainConfigViewModel(toolchain, new UnusedGenerationGateway(), new InlineUiDispatcher(), new FakeWorkspaceService());

        // No compiler chosen yet -> cannot save (a config without a compiler cannot build).
        Assert.False(vm.SaveCommand.CanExecute(null));

        vm.SelectedCompiler = new CompilerChoice("gcc", "GCC", Available: true);
        vm.CompilerPath = @"C:\mingw\bin\gcc.exe";
        vm.IncludeDirs.Add("include");
        vm.Defines.Add("NDEBUG");
        vm.Flags.Add("-O2");

        Assert.True(vm.SaveCommand.CanExecute(null));
        vm.SaveCommand.Execute(null);

        // The committed configuration is exactly what was on the form.
        ToolchainConfiguration saved = toolchain.Current;
        Assert.Equal("gcc", saved.CompilerId);
        Assert.Equal(@"C:\mingw\bin\gcc.exe", saved.CompilerPath);
        Assert.Equal(["include"], saved.IncludeDirs);
        Assert.Equal(["NDEBUG"], saved.Defines);
        Assert.Equal(["-O2"], saved.Flags);
    }

    [Fact]
    public void A_not_installed_compiler_warns_but_can_still_be_saved()
    {
        var vm = new ToolchainConfigViewModel(
            new FakeToolchainService(), new UnusedGenerationGateway(), new InlineUiDispatcher(),
            new FakeWorkspaceService());

        vm.SelectedCompiler = new CompilerChoice("tasking-ctc", "TASKING", Available: false);

        // A compiler you have not installed yet is a legitimate choice (you set its path or install
        // it before running); the dialog warns rather than forbidding it.
        Assert.True(vm.HasSelectedCompilerWarning);
        Assert.True(vm.SaveCommand.CanExecute(null));
    }

    [Fact]
    public void Closing_the_workspace_clears_the_configuration()
    {
        var workspace = new FakeWorkspaceService();
        using var service = new ToolchainService(workspace);
        service.Set(new ToolchainConfiguration("gcc", "", [], [], []));

        workspace.Close();   // a stale compiler must not leak into the next project

        Assert.False(service.Current.HasCompiler);
    }
}
