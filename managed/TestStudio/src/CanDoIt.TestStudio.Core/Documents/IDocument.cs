namespace CanDoIt.TestStudio.Core.Documents;

/// <summary>
/// One open document in the centre well.
/// </summary>
/// <remarks>
/// <para>
/// Deliberately small. A document knows what it IS (key, title) and what it can DO (save, if
/// anything); it does not know where it is docked, whether it is previewed, or which document is
/// active - those are the document MANAGER's concerns. Keeping placement out of the document is
/// what allows the manager to be a pure model and the docking host to be pure translation.
/// </para>
/// <para>
/// <see cref="IDisposable"/> is mandatory, not advisory: closing a document must release its
/// subscriptions in the same operation (Stage 9 §2.2), and that is the primary WPF leak
/// identified in the Stage 7 audit.
/// </para>
/// </remarks>
public interface IDocument : IDisposable
{
    /// <summary>Stable identity. Must never change for the lifetime of the instance.</summary>
    DocumentKey Key { get; }

    /// <summary>Tab text.</summary>
    string Title { get; }

    /// <summary>
    /// Whether this document can ever be saved.
    /// </summary>
    /// <remarks>
    /// Read-only kinds (source, generated code, reports) return false and must expose no save
    /// path at all - generated code being structurally unsaveable is a frozen UX invariant.
    /// </remarks>
    bool CanSave { get; }

    /// <summary>Whether there are unsaved changes. Always false when <see cref="CanSave"/> is false.</summary>
    bool IsDirty { get; }
}
