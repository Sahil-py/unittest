namespace CanDoIt.TestStudio.Core.Abi;

/// <summary>
/// Produces the read-only <see cref="IAbiSnapshot"/> for the open workspace.
/// </summary>
/// <remarks>
/// The single source of code structure for the application. It caches: the snapshot is built
/// once for a given workspace and reused, and rebuilt only when the workspace changes. WPF-free,
/// so it is usable from services, ViewModels and tests alike, and carries no parsing UI.
/// </remarks>
public interface IAbiProvider
{
    /// <summary>
    /// The current snapshot, building it on first use. Never null - with no workspace open it is
    /// an empty snapshot rather than a null the caller must guard.
    /// </summary>
    IAbiSnapshot Current { get; }

    /// <summary>Raised when the snapshot has changed - invalidated, or newly analysed.</summary>
    /// <remarks>
    /// MAY ARRIVE ON ANY THREAD. An engine-backed implementation analyses asynchronously and
    /// raises this from a background thread, so a consumer that touches bound collections or
    /// other UI state MUST marshal through <c>IUiDispatcher</c> first. Stated explicitly because
    /// the earlier scanner raised it synchronously, and code written against that assumption
    /// mutates UI state off-thread the moment the engine backs it.
    /// </remarks>
    event EventHandler? Changed;
}
