using CanDoIt.TestStudio.Core.Engine;
using CommunityToolkit.Mvvm.ComponentModel;

namespace CanDoIt.TestStudio.ViewModels.Documents;

/// <summary>
/// One row of the parameter tree: a name, its C type, the value fed IN and the value expected OUT.
/// </summary>
/// <remarks>
/// <para>
/// INPUT AND EXPECTED ARE COLUMNS ON THE SAME ROW. The first version of this editor rendered three
/// separate lists (inputs, expected values, stubs), which forced the reader to match a parameter in
/// one list against the same parameter in another - and, worse, made a parameter that is DRIVEN BUT
/// NOT CHECKED look identical to one that is verified. That distinction is the whole question a
/// reviewer is auditing, so it has to be visible: an empty Expected cell next to a filled Input
/// cell says "this value goes in and nothing checks what comes out".
/// </para>
/// <para>
/// FLAT ROWS WITH AN EXPLICIT DEPTH, not a nested control. Column alignment across a nested
/// TreeView is fragile in WPF, and the tree will get deep once WI-08 lands structs, arrays and
/// pointer targets. A flattened list with an indent keeps the four columns aligned at any depth and
/// is what the parameter tree will expand into.
/// </para>
/// </remarks>
public sealed partial class ParameterRow : ObservableObject
{
    /// <summary>Pixels of indent per level. One place, so rows cannot drift apart.</summary>
    private const double IndentPerLevel = 14.0;

    /// <summary>Creates a row.</summary>
    public ParameterRow(string name, string typeText, int depth)
    {
        Name = name;
        TypeText = typeText;
        Depth = depth;
    }

    /// <summary>The parameter, field, element or group name.</summary>
    public string Name { get; }

    /// <summary>The C type as written - <c>int</c>, <c>enum</c>, <c>Config*</c>, <c>Limit[4]</c>.</summary>
    public string TypeText { get; }

    /// <summary>Nesting level; 0 for a group root.</summary>
    public int Depth { get; }

    /// <summary>Left indent in pixels, derived from <see cref="Depth"/>.</summary>
    /// <remarks>A double, not a Thickness: this assembly is net8.0 (no WPF), so the view converts
    /// it to a left Margin. Keeping the layer seam clean is worth one tiny converter.</remarks>
    public double Indent => Depth * IndentPerLevel;

    /// <summary>The value driven in, or empty when nothing drives this parameter.</summary>
    public string InputValue { get; init; } = string.Empty;

    /// <summary>The value expected out, or empty when nothing checks it.</summary>
    public string ExpectedValue { get; init; } = string.Empty;

    /// <summary>
    /// True when a value is actually set.
    /// </summary>
    /// <remarks>
    /// EMPTY IS NOT ZERO. A parameter nobody set must be distinguishable from one deliberately set
    /// to 0, or "untested" silently reads as "tested with zero". The view fills set cells so the
    /// difference is visible without reading them.
    /// </remarks>
    public bool HasInput => !string.IsNullOrEmpty(InputValue);

    /// <summary>True when something checks this parameter after the call.</summary>
    public bool HasExpected => !string.IsNullOrEmpty(ExpectedValue);

    /// <summary>A grouping row - <c>&lt;&lt;GLOBAL&gt;&gt;</c>, <c>&lt;&lt;STUBS&gt;&gt;</c>, the subprogram.</summary>
    public bool IsGroup { get; init; }

    /// <summary>The subprogram under test, highlighted to separate it from surrounding context.</summary>
    public bool IsSubject { get; init; }

    /// <summary>A note shown after the value - "global", "not configured", the oracle's provenance.</summary>
    public string Note { get; init; } = string.Empty;

    /// <summary>
    /// How this parameter should be exercised, as the ENGINE classified it.
    /// </summary>
    /// <remarks>
    /// THE EDITOR PICKS ITS CONTROL FROM THIS, never from the type text. Parsing "Config*" or
    /// "LockMode_t" in the UI would be a second type system, weaker than the real one and certain
    /// to disagree with it wherever typedefs or profile extensions are involved.
    /// </remarks>
    public ParameterRole Role { get; init; } = ParameterRole.Scalar;

    /// <summary>The values the engine recommends, with its reason for each.</summary>
    public IReadOnlyList<RecommendedValueRef> AllowedValues { get; init; } = [];

    /// <summary>
    /// True when the value set is CLOSED and the editor must offer a dropdown rather than free text.
    /// </summary>
    /// <remarks>
    /// Enums and booleans are closed - their legal values are exactly the enumerators. An integer's
    /// boundary recommendations are SUGGESTIONS: restricting an int to the three values the strategy
    /// happened to pick would stop an engineer testing the value they actually care about.
    /// </remarks>
    public bool HasClosedValueSet =>
        Role is ParameterRole.Enum or ParameterRole.Boolean && AllowedValues.Count > 0;

    /// <summary>True when the engine has suggestions but the value stays free-text.</summary>
    public bool HasSuggestions => !HasClosedValueSet && AllowedValues.Count > 0;

    /// <summary>Just the value strings, for binding a selector.</summary>
    public IReadOnlyList<string> ValueChoices => [.. AllowedValues.Select(v => v.Value)];

    /// <summary>Child rows. Empty for a leaf.</summary>
    public List<ParameterRow> Children { get; } = [];

    /// <summary>True when this row can be expanded.</summary>
    public bool HasChildren => Children.Count > 0;

    /// <summary>Whether children are shown. Groups start open; nothing is hidden by default.</summary>
    [ObservableProperty]
    private bool _isExpanded = true;

    /// <summary>The expander glyph, or blank for a leaf.</summary>
    public string Glyph => !HasChildren ? string.Empty : IsExpanded ? "−" : "+";

    partial void OnIsExpandedChanged(bool value) => OnPropertyChanged(nameof(Glyph));
}
