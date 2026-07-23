using System.Collections.Immutable;

namespace CanDoIt.TestStudio.Core.Theming;

/// <summary>
/// The canonical list of design-token names defined by Stage 5.1 §14.
/// </summary>
/// <remarks>
/// <para>
/// WHY THIS TYPE EXISTS AT ALL. Stage 5.1 §15.1 requires components to reference token
/// NAMES and never literal colours or sizes, and Stage 5.1 §1 requires the two themes to
/// differ ONLY in colour. Both are stated as rules - and a rule nothing checks is a rule
/// that decays. This list is what turns them into tests: the theme dictionaries are
/// asserted against it, so a token added to Dark but forgotten in Light fails the build
/// rather than shipping as a missing brush.
/// </para>
/// <para>
/// WHY THE NAMES LOOK UNUSUAL. The keys are the literal token names from the design system
/// ("surface.editor"), not WPF-conventional PascalCase ("SurfaceEditorBrush"). That is a
/// deliberate trade: the convention buys familiarity, the literal names buy MECHANICAL
/// TRACEABILITY - a reviewer, or a test, can diff §14 against the XAML directly. Over ten
/// years the traceability is worth more than the convention.
/// </para>
/// <para>
/// This type intentionally contains no colour VALUES. Values live in the theme dictionaries
/// where a designer can change them; only the vocabulary lives here.
/// </para>
/// </remarks>
public static class DesignTokens
{
    /// <summary>
    /// Tokens whose value depends on the active theme. Every name here MUST be defined by
    /// every theme dictionary, or the application would render a missing-resource exception
    /// the first time that surface was shown.
    /// </summary>
    public static readonly ImmutableArray<string> ColourTokens = ImmutableArray.Create(
        // Surfaces (§2 "Surfaces & structure")
        "surface.editor",
        "surface.panel",
        "surface.chrome",
        "surface.raised",
        "surface.status",
        "surface.readonly",
        "border.subtle",
        "border.strong",

        // Text
        "text.primary",
        "text.secondary",
        "text.muted",
        "text.disabled",
        "text.inverse",

        // Brand & interaction
        "brand.primary",
        "brand.hover",
        "brand.pressed",
        "brand.subtle",
        "selection.active",
        "selection.inactive",
        "hover.bg",
        "focus.ring",

        // Status. Note "state.running" is brand-coloured, not green: Stage 5.1 §18
        // reserves green for PASSED so the eye never conflates "start" with "success".
        "state.success",
        "state.error",
        "state.warning",
        "state.info",
        "state.running",
        "state.neutral",

        // Status tints - the same hue at 12% alpha, for row backgrounds and diff gutters.
        // Defined explicitly rather than computed so the value is reviewable in the theme.
        "state.success.tint",
        "state.error.tint",
        "state.warning.tint");

    /// <summary>
    /// Tokens that are identical in every theme: typography, spacing, sizing, shape, motion.
    /// </summary>
    /// <remarks>
    /// These live in a dictionary that contains no colours, which is how Stage 5.1 §1
    /// ("themes differ only in colour") is enforced structurally rather than by discipline.
    /// Swapping a theme cannot change layout, because no layout value is in the file
    /// being swapped.
    /// </remarks>
    public static readonly ImmutableArray<string> SharedTokens = ImmutableArray.Create(
        // Typography (§3)
        "font.ui",
        "font.mono",
        "font.size.xs",
        "font.size.sm",
        "font.size.md",
        "font.size.lg",
        "font.size.xl",
        "font.weight.regular",
        "font.weight.semibold",

        // Spacing scale (§4) - 4px grid. Only these values are permitted.
        "space.2",
        "space.4",
        "space.8",
        "space.12",
        "space.16",
        "space.24",
        "space.32",
        "space.48",

        // Composed paddings. XAML cannot do arithmetic, so the Thicknesses components
        // actually need are named here rather than reconstructed at each use site.
        "padding.control",
        "padding.panel",
        "padding.editor",
        "padding.dialog",

        // Sizing rhythm (§4)
        "size.row.dense",
        "size.row.comfortable",
        "size.header.column",
        "size.header.toolwindow",
        "size.statusbar",
        "size.tab",
        "size.toolbar",
        "size.control.compact",
        "size.control.standard",
        "size.button.primary",
        "icon.inline",
        "icon.tree",
        "icon.toolbar",
        "icon.empty",

        // Shape (§6). Panels are square; only controls and badges are rounded, and only 3px.
        "radius.control",
        "radius.panel",
        "radius.badge",

        // Motion (§14). Three permitted transitions; everything else is banned by §1.
        "motion.panel",
        "motion.toast");

    /// <summary>Every token name the application defines, colour and shared alike.</summary>
    public static ImmutableArray<string> All { get; } =
        ColourTokens.AddRange(SharedTokens);
}
