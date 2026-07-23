using CanDoIt.TestStudio.Core.Documents;
using CommunityToolkit.Mvvm.ComponentModel;

namespace CanDoIt.TestStudio.ViewModels.Documents;

/// <summary>
/// The Welcome document: the entry point shown when no project is open.
/// </summary>
/// <remarks>
/// A DOCUMENT, not a pane. It occupies the centre well like any other work surface and closes
/// like one, which is why it costs nothing when a project is open. Previously it was modelled as
/// a tool pane, which forced it to occupy permanent frame space it had not earned.
/// </remarks>
public sealed partial class WelcomeDocumentViewModel : ObservableObject, IDocument
{
    /// <inheritdoc />
    public DocumentKey Key => DocumentKey.Welcome;

    /// <inheritdoc />
    public string Title => "Welcome";

    /// <inheritdoc />
    /// <remarks>Nothing here is editable, so no save path exists at all.</remarks>
    public bool CanSave => false;

    /// <inheritdoc />
    public bool IsDirty => false;

    /// <inheritdoc />
    public void Dispose()
    {
        // Nothing subscribed yet. The method stays because IDocument requires disposal to be
        // part of every document's contract - the moment this VM observes a service, the hook
        // is already here rather than being retrofitted after a leak.
    }
}
