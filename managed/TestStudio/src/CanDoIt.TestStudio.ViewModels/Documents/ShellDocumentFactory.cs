using CanDoIt.TestStudio.Core.Documents;

namespace CanDoIt.TestStudio.ViewModels.Documents;

/// <summary>
/// Creates the document kinds the shell itself owns.
/// </summary>
/// <remarks>
/// Features supply their own factories for the kinds they own; the document manager asks each in
/// turn. That is what lets a new document kind arrive without the manager - or this factory -
/// changing at all.
/// </remarks>
public sealed class ShellDocumentFactory : IDocumentFactory
{
    private readonly Func<WelcomeDocumentViewModel> _welcomeFactory;

    /// <summary>Creates the factory.</summary>
    /// <param name="welcomeFactory">
    /// Resolves a Welcome document from the container. A factory delegate rather than an
    /// instance, so a closed-and-reopened document is genuinely fresh (Stage 9 §2.2).
    /// </param>
    public ShellDocumentFactory(Func<WelcomeDocumentViewModel> welcomeFactory) =>
        _welcomeFactory = welcomeFactory ?? throw new ArgumentNullException(nameof(welcomeFactory));

    /// <inheritdoc />
    public bool CanCreate(DocumentKind kind) => kind is DocumentKind.Welcome;

    /// <inheritdoc />
    public IDocument Create(DocumentKey key) => key.Kind switch
    {
        DocumentKind.Welcome => _welcomeFactory(),
        _ => throw new ArgumentOutOfRangeException(
                nameof(key), key.Kind, "This factory does not create that kind."),
    };
}
