using CanDoIt.TestStudio.Core.Engine;

namespace CanDoIt.TestStudio.ViewModels;

/// <summary>
/// The generated tests currently known to the UI, keyed by function.
/// </summary>
/// <remarks>
/// ONE source of truth for two surfaces. The Project Explorer shows tests nested under the
/// function that owns them, and the Test Explorer lists them with their details; if each held its
/// own copy they would disagree the moment a run wrote verdicts back, and the tree would quietly
/// show stale results.
///
/// This is a CACHE of the engine's model, never an authority over it. Whatever the engine last
/// returned is what is stored - nothing here derives, merges or repairs test data.
/// </remarks>
public sealed class GeneratedTestStore
{
    private readonly Dictionary<string, IReadOnlyList<TestCaseRef>> _byCut = new(StringComparer.Ordinal);
    private readonly object _gate = new();

    /// <summary>Raised after any change, so views can refresh. May arrive on any thread.</summary>
    public event EventHandler? Changed;

    /// <summary>The tests generated for a function, or empty when none have been.</summary>
    public IReadOnlyList<TestCaseRef> For(string cutName)
    {
        lock (_gate)
        {
            return _byCut.TryGetValue(cutName, out IReadOnlyList<TestCaseRef>? tests) ? tests : [];
        }
    }

    /// <summary>Whether a function has generated tests. Used to decide if a node has children.</summary>
    public bool Has(string cutName)
    {
        lock (_gate)
        {
            return _byCut.TryGetValue(cutName, out IReadOnlyList<TestCaseRef>? t) && t.Count > 0;
        }
    }

    /// <summary>Every function that currently has tests.</summary>
    public IReadOnlyList<string> Functions()
    {
        lock (_gate)
        {
            return _byCut.Keys.ToArray();
        }
    }

    /// <summary>
    /// Replaces a function's tests wholesale.
    /// </summary>
    /// <remarks>
    /// Replace, never merge. Regeneration and execution both return the complete current set, so
    /// merging could only ever resurrect cases the engine no longer reports.
    /// </remarks>
    public void Set(string cutName, IReadOnlyList<TestCaseRef> tests)
    {
        lock (_gate)
        {
            _byCut[cutName] = tests;
        }

        Changed?.Invoke(this, EventArgs.Empty);
    }

    /// <summary>Forgets everything, e.g. when the workspace closes.</summary>
    public void Clear()
    {
        lock (_gate)
        {
            _byCut.Clear();
        }

        Changed?.Invoke(this, EventArgs.Empty);
    }
}
