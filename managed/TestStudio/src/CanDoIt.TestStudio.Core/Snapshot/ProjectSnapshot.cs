namespace CanDoIt.TestStudio.Core.Snapshot;

/// <summary>
/// An immutable, read-only picture of a project's structure at one instant.
/// </summary>
/// <remarks>
/// <para>
/// THE MANAGED MIRROR OF THE ABI SNAPSHOT (Stage 7.1 §4). The engine produces a project's
/// structure as a single flat buffer; this is that buffer decoded into an immutable object
/// graph. It is deliberately a plain data model with no behaviour: it is traversed to build
/// the Explorer and read for the Properties pane, and never mutated - editing is a later
/// phase and a different path entirely.
/// </para>
/// <para>
/// Immutability is load-bearing here. The whole graph is produced once, off the UI thread,
/// and thereafter only read; making it immutable means it can be handed to the UI thread
/// without a copy and without a lock, and it cannot drift from what the engine reported.
/// The node ViewModels hold slices of this graph and never change it.
/// </para>
/// </remarks>
public sealed record ProjectSnapshot(
    string Name,
    string Path,
    IReadOnlyList<EnvironmentSnapshot> Environments)
{
    /// <summary>Total units across all environments. Precomputed for the Properties pane.</summary>
    public int UnitCount => Environments.Sum(e => e.Units.Count);
}

/// <summary>One environment: a build/stub configuration over a set of units.</summary>
public sealed record EnvironmentSnapshot(
    string Name,
    string Toolchain,
    IReadOnlyList<UnitSnapshot> Units);

/// <summary>One translation unit (a source file) and the functions the engine found in it.</summary>
public sealed record UnitSnapshot(
    string Name,
    string Path,
    UnitRole Role,
    IReadOnlyList<FunctionSnapshot> Functions);

/// <summary>How a unit participates: the code under test, a stubbed dependency, or excluded.</summary>
public enum UnitRole
{
    UnitUnderTest,
    Stub,
    Exclude
}

/// <summary>One function-under-test and the test cases authored for it.</summary>
public sealed record FunctionSnapshot(
    string Name,
    string Signature,
    int Complexity,
    IReadOnlyList<TestSnapshot> Tests);

/// <summary>One test case. Read-only here - authoring lives in a later phase.</summary>
public sealed record TestSnapshot(
    int Id,
    string Name,
    string Category,
    TestResult LastResult);

/// <summary>The outcome of a test's most recent run, mirroring the ABI's last-result field.</summary>
public enum TestResult
{
    Unknown,
    Passed,
    Failed,
    Error,
    Skipped
}
