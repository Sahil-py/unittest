namespace CanDoIt.TestStudio.Core.Documents;

/// <summary>How a document occupies the well.</summary>
/// <remarks>
/// The deciding rule (Stage 8.1 §3.1): <b>preview is for browsing, pinned is for working.</b>
/// A document opened to read while deciding is a preview and is reused; a document opened to
/// work on, or named explicitly by the user, is pinned and is never reused.
/// </remarks>
public enum OpenMode
{
    /// <summary>Transient. Occupies the single preview slot and is evicted by the next preview.</summary>
    Preview,

    /// <summary>Persistent. Never reused, never evicted, survives restart if the project reopens.</summary>
    Pinned,
}
