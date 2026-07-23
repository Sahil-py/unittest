namespace CanDoIt.TestStudio.Core.Engine;

/// <summary>
/// The compiler and build settings a project is tested with - DECLARED by the engineer, not guessed.
/// </summary>
/// <remarks>
/// <para>
/// A certification tool must be able to state exactly which toolchain and configuration produced its
/// results. The same configuration drives BOTH analysis (which <c>#if</c> branches survive
/// preprocessing) and execution (how the harness is built), so it is one object, not two.
/// </para>
/// <para>
/// A record for value equality: the engine session reuses its native project while the unit AND the
/// configuration are unchanged, and recreates it when either differs. Comparing two configurations
/// by value is what makes that decision correct.
/// </para>
/// <para>
/// <see cref="CompilerId"/> names a discovered execution backend (e.g. "gcc", "host-msvc"); empty
/// means "let the engine pick", the pre-configuration default. <see cref="CompilerPath"/> is
/// OPTIONAL - empty means the backend discovers the compiler on PATH, which is the normal case; it
/// is an override for a compiler that is not on PATH or when a specific version is required.
/// </para>
/// </remarks>
public sealed record ToolchainConfiguration(
    string CompilerId,
    string CompilerPath,
    IReadOnlyList<string> IncludeDirs,
    IReadOnlyList<string> Defines,
    IReadOnlyList<string> Flags)
{
    /// <summary>The pre-configuration default: no explicit compiler, nothing declared.</summary>
    public static ToolchainConfiguration None { get; } =
        new(string.Empty, string.Empty, [], [], []);

    /// <summary>Whether a compiler has been explicitly chosen (vs. leaving the engine to pick).</summary>
    public bool HasCompiler => !string.IsNullOrWhiteSpace(CompilerId);

    /// <summary>
    /// Whether this is enough to build and run: a compiler must be chosen. Include dirs, defines and
    /// flags are all legitimately empty for a self-contained unit, so they are not required.
    /// </summary>
    public bool IsRunnable => HasCompiler;
}
