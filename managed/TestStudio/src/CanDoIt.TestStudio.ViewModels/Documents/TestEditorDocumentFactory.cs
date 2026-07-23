using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Threading;

namespace CanDoIt.TestStudio.ViewModels.Documents;

/// <summary>
/// Creates <see cref="TestEditorDocumentViewModel"/>s for <see cref="DocumentKind.TestEditor"/>
/// (WI-07).
/// </summary>
/// <remarks>
/// Registered ahead of the placeholder factory, which previously owned this kind - opening a test
/// produced a "coming soon" page. The subject key is <c>unit::function</c>, so the function name is
/// recovered from it rather than passed separately: the key is the only thing that survives session
/// persistence, and a document restored at startup has nothing else to go on.
/// </remarks>
public sealed class TestEditorDocumentFactory : IDocumentFactory
{
    private const string Separator = "::";

    private readonly GeneratedTestStore _store;
    private readonly IUiDispatcher _dispatcher;

    /// <summary>Creates the factory over the shared test store.</summary>
    public TestEditorDocumentFactory(GeneratedTestStore store, IUiDispatcher dispatcher)
    {
        _store = store ?? throw new ArgumentNullException(nameof(store));
        _dispatcher = dispatcher ?? throw new ArgumentNullException(nameof(dispatcher));
    }

    /// <inheritdoc />
    public bool CanCreate(DocumentKind kind) => kind is DocumentKind.TestEditor;

    /// <inheritdoc />
    public IDocument Create(DocumentKey key)
    {
        if (key.Kind != DocumentKind.TestEditor)
        {
            throw new ArgumentOutOfRangeException(
                nameof(key), key.Kind, "This factory does not create that kind.");
        }

        return new TestEditorDocumentViewModel(key, FunctionFrom(key.SubjectKey), _store, _dispatcher);
    }

    /// <summary>The function name out of a <c>unit::function</c> subject key.</summary>
    /// <remarks>
    /// A key with no separator yields the whole string rather than throwing: a malformed or
    /// hand-edited session file should open an empty editor, not prevent the shell from starting.
    /// </remarks>
    private static string FunctionFrom(string subjectKey)
    {
        if (string.IsNullOrEmpty(subjectKey))
        {
            return string.Empty;
        }

        int at = subjectKey.LastIndexOf(Separator, StringComparison.Ordinal);
        return at >= 0 && at + Separator.Length < subjectKey.Length
            ? subjectKey[(at + Separator.Length)..]
            : subjectKey;
    }
}
