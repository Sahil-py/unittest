namespace CanDoIt.TestStudio.Core.Session;

/// <summary>A workspace the user opened before, for the Recent list.</summary>
/// <param name="Path">Full path to the folder.</param>
/// <param name="LastOpened">When it was last opened, for ordering newest-first.</param>
public readonly record struct RecentWorkspace(string Path, DateTimeOffset LastOpened);

/// <summary>
/// The Recent Workspaces list: recently opened folders, newest first.
/// </summary>
/// <remarks>
/// Independent of session restoration by design: a user can reopen a recent folder even when
/// session restore is off or has failed. Entries pointing at folders that no longer exist are
/// dropped automatically, so the list never offers a dead path.
/// </remarks>
public interface IRecentWorkspaces
{
    /// <summary>Recent folders, newest first, excluding any that no longer exist.</summary>
    IReadOnlyList<RecentWorkspace> Items { get; }

    /// <summary>
    /// Records <paramref name="path"/> as just opened: moves it to the front, de-duplicates,
    /// caps the list, drops missing folders, and persists.
    /// </summary>
    void Add(string path);

    /// <summary>Raised after <see cref="Items"/> changes.</summary>
    event EventHandler? Changed;
}
