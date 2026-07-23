namespace CanDoIt.TestStudio.Core.Theming;

/// <summary>
/// Which colour theme is applied.
/// </summary>
/// <remarks>
/// WHY AN ENUM AND NOT A BOOL: Stage 5.1 specifies exactly two themes today, but a bool
/// (<c>IsDarkTheme</c>) forces every future addition - high-contrast, for instance, which
/// accessibility work tends to want - to be a breaking change at every call site. An enum
/// costs nothing now and absorbs that addition as a new member.
/// </remarks>
public enum ThemeVariant
{
    /// <summary>The default. Stage 5.1 §1: engineering tools are used for long sessions.</summary>
    Dark = 0,

    /// <summary>Shipped at parity with Dark, never as an afterthought (Stage 5.1 §1).</summary>
    Light = 1,
}
