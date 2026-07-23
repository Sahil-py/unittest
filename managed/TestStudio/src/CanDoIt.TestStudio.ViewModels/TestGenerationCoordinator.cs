using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Core.Workspace;

namespace CanDoIt.TestStudio.ViewModels;

/// <summary>
/// One unit of work: generate tests for one function in one translation unit.
/// </summary>
public readonly record struct GenerationTarget(string UnitPath, string CutName);

/// <summary>
/// Turns a SELECTION into generation work, and shows the result.
/// </summary>
/// <remarks>
/// The operation belongs to the object it affects: a user acts on a project, a file or a function,
/// and the scope follows from what they picked rather than from which pane they happen to be in.
/// Selecting a function in one pane and then travelling to another to press a button separates the
/// verb from the noun, which is exactly the context switch this removes.
///
/// SCOPE IS RESOLVED HERE, ONCE. Every scope ends in the same
/// <see cref="IEngineGateway.GenerateTestsAsync"/> call - only the set of targets differs - so
/// there is a single generation path and the gateway stays free of UI concepts.
/// </remarks>
public sealed class TestGenerationCoordinator(
    IAbiProvider abi,
    IWorkspaceService workspace,
    TestOperations operations,
    IToolchainService toolchain)
{
    private readonly IAbiProvider _abi = abi ?? throw new ArgumentNullException(nameof(abi));
    private readonly IWorkspaceService _workspace = workspace ?? throw new ArgumentNullException(nameof(workspace));
    private readonly TestOperations _operations = operations ?? throw new ArgumentNullException(nameof(operations));
    private readonly IToolchainService _toolchain = toolchain ?? throw new ArgumentNullException(nameof(toolchain));

    /// <summary>
    /// Resolves what a selection means for generation.
    /// </summary>
    /// <remarks>
    /// Public so the interaction layer can ask "would this do anything?" before offering a command,
    /// rather than enabling one that turns out to be a no-op.
    /// </remarks>
    public IReadOnlyList<GenerationTarget> Resolve(Selection? selection)
    {
        IAbiSnapshot snapshot = _abi.Current;

        switch (selection)
        {
            // A function: exactly itself.
            case { Kind: SelectedKind.Function, Model: IFunctionSymbol fn }:
                return [new GenerationTarget(fn.Location.File, fn.Name)];

            // A TEST CASE: the function that owns it. Selecting a case and choosing Run acts on that
            // function's suite - single-test execution is not yet a distinct engine call, so the
            // honest scope is the whole function rather than a promise we cannot keep. Resolving the
            // owning function (rather than returning nothing) is also what enables Run/Baseline from
            // a selected test at all.
            case { Kind: SelectedKind.Test, Model: TestCaseRef test }:
                return OwningFunctionOf(snapshot, test.Cut);

            // A file: every function it defines.
            case { Kind: SelectedKind.File, Model: WorkspaceItem file }:
                return FunctionsIn(snapshot, file.FullPath);

            case { Kind: SelectedKind.Unit, Model: ITranslationUnit unit }:
                return unit.Functions
                    .Select(f => new GenerationTarget(unit.Path, f.Name))
                    .ToArray();

            // A project or folder: everything analysed beneath it. A folder narrows by path so
            // selecting a subtree does not silently generate for the whole workspace.
            case { Kind: SelectedKind.Project }:
                return AllFunctions(snapshot);

            case { Kind: SelectedKind.Folder, Model: WorkspaceItem folder }:
                return AllFunctions(snapshot)
                    .Where(t => t.UnitPath.StartsWith(folder.FullPath, StringComparison.OrdinalIgnoreCase))
                    .ToArray();

            default:
                return [];
        }
    }

    /// <summary>A short description of what a generation would cover, for menus and status text.</summary>
    public static string DescribeScope(IReadOnlyList<GenerationTarget> targets) => targets.Count switch
    {
        0 => "nothing to generate",
        1 => targets[0].CutName + "()",
        _ => $"{targets.Count} functions",
    };

    /// <summary>
    /// Generates for everything the selection covers, then shows and focuses the result.
    /// </summary>
    public async Task GenerateAsync(Selection? selection, CancellationToken cancellationToken = default)
    {
        IReadOnlyList<GenerationTarget> targets = Resolve(selection);
        if (targets.Count == 0)
        {
            return;
        }

        // The include path comes from the same inference analysis uses, so generation cannot be
        // compiled against a different view of the project than it was analysed against.
        WorkspaceLayout.Inputs inputs = WorkspaceLayout.Derive(_workspace.Current);

        // The DECLARED toolchain drives how the harness is built. Its include dirs win when the user
        // set them explicitly; otherwise fall back to the inferred ones, so an unconfigured project
        // still generates. The compiler/defines/flags come only from what the user declared.
        ToolchainConfiguration declared = _toolchain.Current;
        IReadOnlyList<string> includeDirs =
            declared.IncludeDirs.Count > 0 ? declared.IncludeDirs : inputs.IncludeDirs;
        ToolchainConfiguration effective = declared with { IncludeDirs = includeDirs };

        // Results flow into the shared store, which the Project Explorer already reflects - the
        // tests appear under their function in the one tree, without a second pane to visualise
        // them. There is no "show the Test Explorer" step because there is no Test Explorer.
        foreach (GenerationTarget target in targets)
        {
            if (cancellationToken.IsCancellationRequested)
            {
                break;
            }

            await _operations
                .GenerateAsync(target.UnitPath, target.CutName, effective, cancellationToken)
                .ConfigureAwait(false);
        }
    }

    /// <summary>Runs a function's generated tests; verdicts land in the store and the status line.</summary>
    public Task RunAsync(string cutName, CancellationToken cancellationToken = default) =>
        _operations.RunForAsync(cutName, cancellationToken);

    /// <summary>Records a baseline for a function's generated tests.</summary>
    public Task RecordBaselineAsync(string cutName, CancellationToken cancellationToken = default) =>
        _operations.RecordBaselineForAsync(cutName, cancellationToken);

    /// <summary>The function that defines <paramref name="cutName"/>, as a single target, or none.</summary>
    private static IReadOnlyList<GenerationTarget> OwningFunctionOf(IAbiSnapshot snapshot, string cutName)
    {
        foreach (ITranslationUnit unit in snapshot.TranslationUnits)
        {
            foreach (IFunctionSymbol fn in unit.Functions)
            {
                if (string.Equals(fn.Name, cutName, StringComparison.Ordinal))
                {
                    return [new GenerationTarget(unit.Path, fn.Name)];
                }
            }
        }

        return [];
    }

    private static IReadOnlyList<GenerationTarget> FunctionsIn(IAbiSnapshot snapshot, string path)
    {
        ITranslationUnit? unit = snapshot.FindTranslationUnit(path);
        return unit is null
            ? []
            : unit.Functions.Select(f => new GenerationTarget(unit.Path, f.Name)).ToArray();
    }

    private static IReadOnlyList<GenerationTarget> AllFunctions(IAbiSnapshot snapshot) =>
        snapshot.TranslationUnits
            .SelectMany(u => u.Functions.Select(f => new GenerationTarget(u.Path, f.Name)))
            .ToArray();
}
