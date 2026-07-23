using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Core.Threading;
using CanDoIt.TestStudio.Core.Workspace;

namespace CanDoIt.TestStudio.ViewModels.Documents;

/// <summary>
/// Creates <see cref="SourceDocumentViewModel"/>s for source-file documents (M3), wired for the
/// per-line coverage overlay.
/// </summary>
/// <remarks>
/// Owns <see cref="DocumentKind.FunctionSource"/>. The file's real path is resolved from the open
/// workspace (the key is normalised for identity and cannot address the file directly). The engine
/// gateway, test store, analysis snapshot and dispatcher are handed to the document so it can layer
/// coverage on reactively once tests have run.
/// </remarks>
public sealed class SourceDocumentFactory : IDocumentFactory
{
    private readonly IWorkspaceService _workspace;
    private readonly IEngineGateway? _gateway;
    private readonly GeneratedTestStore? _tests;
    private readonly IAbiProvider? _abi;
    private readonly IUiDispatcher? _dispatcher;
    private readonly ISelectionContext? _selection;

    /// <summary>
    /// Creates the factory. The coverage services are OPTIONAL: without them a source file still
    /// opens as read-only text, just with no overlay - which is all a browsing-only context (and
    /// the source-view tests) needs.
    /// </summary>
    public SourceDocumentFactory(
        IWorkspaceService workspace, IEngineGateway? gateway = null, GeneratedTestStore? tests = null,
        IAbiProvider? abi = null, IUiDispatcher? dispatcher = null, ISelectionContext? selection = null)
    {
        _workspace = workspace ?? throw new ArgumentNullException(nameof(workspace));
        _gateway = gateway;
        _tests = tests;
        _abi = abi;
        _dispatcher = dispatcher;
        _selection = selection;
    }

    /// <inheritdoc />
    public bool CanCreate(DocumentKind kind) => kind is DocumentKind.FunctionSource;

    /// <inheritdoc />
    public IDocument Create(DocumentKey key)
    {
        if (key.Kind != DocumentKind.FunctionSource)
        {
            throw new ArgumentOutOfRangeException(
                nameof(key), key.Kind, "This factory does not create that kind.");
        }

        // Null path is handled by the document itself, which shows a "no longer available" note
        // rather than failing to open.
        string? path = _workspace.Current?.ResolveFile(key.SubjectKey);
        return new SourceDocumentViewModel(key, path, _gateway, _tests, _abi, _dispatcher, _selection);
    }
}
