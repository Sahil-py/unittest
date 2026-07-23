using CanDoIt.TestStudio.Core.Documents;
using CommunityToolkit.Mvvm.ComponentModel;

namespace CanDoIt.TestStudio.ViewModels.Documents;

/// <summary>
/// A minimal, read-only stand-in for a document kind whose real feature is not built yet.
/// </summary>
/// <remarks>
/// It exists so the navigation pipeline works end-to-end today: activating an Explorer node
/// opens a real document that renders, rather than throwing because no factory owns the kind.
/// When the owning feature (Test Editor at M4, the Source viewer, Project Overview) ships, it
/// registers its own factory for that kind and this stand-in stops being consulted for it -
/// exactly the "features come and go without the manager changing" property the design relies on.
/// It states plainly what it is (Stage 5 §12), never pretending to be finished work.
/// </remarks>
public sealed partial class PlaceholderDocumentViewModel : ObservableObject, IDocument
{
    /// <summary>Creates a placeholder for <paramref name="key"/>.</summary>
    public PlaceholderDocumentViewModel(DocumentKey key)
    {
        Key = key;
        Title = TitleFor(key);
    }

    /// <inheritdoc />
    public DocumentKey Key { get; }

    /// <inheritdoc />
    public string Title { get; }

    /// <summary>The subject this document represents (a path or identity), for display.</summary>
    public string Subject => Key.SubjectKey;

    /// <summary>Honest empty-state text: what this surface will be, not a blank pane.</summary>
    public string Message => $"{Kind(Key.Kind)} is not implemented yet.";

    /// <inheritdoc />
    public bool CanSave => false;

    /// <inheritdoc />
    public bool IsDirty => false;

    /// <inheritdoc />
    public void Dispose()
    {
        // Nothing subscribed; the hook is present because IDocument requires disposal of every
        // document, so the moment this VM observes a service it is already here.
    }

    private static string TitleFor(DocumentKey key)
    {
        string leaf = LastSegment(key.SubjectKey);
        return key.Kind switch
        {
            DocumentKind.ProjectOverview => string.IsNullOrEmpty(leaf) ? "Overview" : $"Overview — {leaf}",
            DocumentKind.FunctionSource => string.IsNullOrEmpty(leaf) ? "Source" : leaf,
            DocumentKind.TestEditor => string.IsNullOrEmpty(leaf) ? "Test" : $"Test — {leaf}",
            _ => key.Kind.ToString(),
        };
    }

    private static string Kind(DocumentKind kind) => kind switch
    {
        DocumentKind.ProjectOverview => "The Project Overview",
        DocumentKind.FunctionSource => "The Source viewer",
        DocumentKind.TestEditor => "The Test Editor",
        _ => kind.ToString(),
    };

    private static string LastSegment(string subject)
    {
        if (string.IsNullOrEmpty(subject))
        {
            return string.Empty;
        }

        int slash = subject.LastIndexOf('/');
        return slash >= 0 && slash < subject.Length - 1 ? subject[(slash + 1)..] : subject;
    }
}
