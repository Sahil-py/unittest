namespace CanDoIt.TestStudio.Core.Engine;

/// <summary>Why an oracle is what it is - the engine's own classification.</summary>
public enum TestOracleClass { Automatic = 0, StubDriven, UserRequired, Unknown }

/// <summary>
/// What the expectation is anchored to. Golden detects CHANGE, not correctness - a test that
/// passes against a golden baseline proves behaviour still matches what was recorded, not that
/// the behaviour is right. The distinction has to survive into the UI.
/// </summary>
public enum TestOracleKind { None = 0, Golden, User, Specification }

/// <summary>
/// Who owns a test, and therefore what regeneration may do to it.
/// </summary>
/// <remarks>
/// Generated: the engine owns it entirely and may replace it freely.
/// Edited: generated, then modified by an engineer - regeneration must not silently discard their
/// changes. Manual: authored by an engineer; the engine never touches it.
///
/// Generated is the default deliberately. A project saved before this field existed contains only
/// engine-generated tests, and defaulting the other way would freeze them against every future
/// improvement.
/// </remarks>
public enum TestOrigin { Generated = 0, Edited, Manual }

/// <summary>The verdict of the last execution, or NotRun when the test has never been executed.</summary>
public enum TestVerdict { NotRun = 0, Pass, Fail, Error, Skipped }

/// <summary>One parameter or global a test drives.</summary>
/// <remarks>
/// Carries its own <see cref="Role"/> and <see cref="AllowedValues"/> so the editor can choose the
/// right control WITHOUT re-deriving the type. Both come from the engine's test plan, joined by
/// name at projection time - the UI never parses a type string to decide what a value means.
/// </remarks>
public readonly record struct TestInputRef(
    bool IsGlobal,
    string Target,
    string TypeText,
    string Value,
    ParameterRole Role,
    IReadOnlyList<RecommendedValueRef> AllowedValues)
{
    /// <summary>Convenience for fixtures and older call sites: a plain scalar with no suggestions.</summary>
    public TestInputRef(bool isGlobal, string target, string typeText, string value)
        : this(isGlobal, target, typeText, value, ParameterRole.Scalar, []) { }

    /// <summary>
    /// True when the engine enumerated the complete set of legal values, so the editor must offer a
    /// CLOSED list rather than free text.
    /// </summary>
    /// <remarks>
    /// Only enums and booleans are closed. A boundary recommendation for an int is a SUGGESTION -
    /// restricting an int to the three values the strategy happened to pick would silently prevent
    /// an engineer from testing the value they actually care about.
    /// </remarks>
    public bool HasClosedValueSet =>
        Role is ParameterRole.Enum or ParameterRole.Boolean && AllowedValues.Count > 0;
}

/// <summary>How one stub behaves for a test, and what is expected of it.</summary>
public readonly record struct TestStubRef(
    string Name,
    bool ConfigureReturn,
    long ReturnValue,
    bool ExpectCalled,
    long ExpectedCallCount);

/// <summary>
/// How a parameter should be exercised, as the engine's strategy classified it (M8 ParamRole).
/// </summary>
/// <remarks>
/// THE EDITOR'S CONTROL IS CHOSEN BY THIS, never by inspecting the type text. An enum gets a
/// dropdown of its enumerators, a boolean gets two values, a pointer gets null-or-target. Guessing
/// the shape from a type string would be a second, weaker type system living in the UI - and it
/// would disagree with the engine exactly where typedefs and profile extensions make it hard.
/// </remarks>
public enum ParameterRole { Scalar = 0, Pointer, Enum, Boolean, Struct, FunctionPtr, Unknown }

/// <summary>A value the engine recommends for a parameter, and WHY it recommends it.</summary>
/// <remarks>
/// <paramref name="Why"/> is the engine's own rationale, never invented in the UI. It is what lets
/// the editor offer a value AND justify it, rather than presenting a number with no provenance.
/// </remarks>
public readonly record struct RecommendedValueRef(string Value, string Category, string Why);

/// <summary>A global the oracle expects the CUT to have written.</summary>
public readonly record struct ExpectedGlobalRef(string Name, long Value);

/// <summary>
/// One generated test case, exactly as the engine models it. READ-ONLY: the engine owns the
/// canonical model and the UI renders it, so nothing here is settable.
/// </summary>
public sealed record TestCaseRef(
    int Id,
    string Name,
    string Cut,
    string Category,
    string Justification,
    TestOracleClass OracleClass,
    TestOracleKind OracleKind,
    string OracleReason,
    bool HasExpectedReturn,
    long ExpectedReturn,
    TestVerdict LastResult,
    TestOrigin Origin,
    bool Enabled,
    string StableKey,
    IReadOnlyList<TestInputRef> Inputs,
    IReadOnlyList<TestStubRef> Stubs,
    IReadOnlyList<ExpectedGlobalRef> ExpectedGlobals,
    IReadOnlyList<string> Requirements);

/// <summary>Generate tests for ONE function-under-test.</summary>
/// <remarks>
/// <see cref="Toolchain"/> carries the DECLARED compiler, defines and flags the harness will be
/// built with. It is optional so callers that have not configured a toolchain still generate
/// (the engine then picks a backend, the pre-configuration behaviour). When present it is applied
/// to the engine project before generation, and the engine captures it onto the generated tests so
/// a later run builds them exactly as configured.
/// </remarks>
public sealed record GenerateTestsRequest(
    string UnitPath,
    string CutName,
    IReadOnlyList<string> IncludeDirs,
    ToolchainConfiguration? Toolchain = null);

/// <summary>
/// The result of generating tests for one function.
/// </summary>
/// <remarks>
/// Zero cases is a legitimate ANALYSIS OUTCOME, not a failure: when a function exposes no drivable
/// inputs, no observable dependencies and no branches, there is no requirement to derive and the
/// engine deliberately emits no placeholder test. <see cref="IsDegenerate"/> names that case so the
/// UI can report it rather than showing a silently empty list.
/// </remarks>
public sealed record TestGenerationResult(
    string CutName,
    IReadOnlyList<TestCaseRef> Tests)
{
    public bool IsDegenerate => Tests.Count == 0;
}
