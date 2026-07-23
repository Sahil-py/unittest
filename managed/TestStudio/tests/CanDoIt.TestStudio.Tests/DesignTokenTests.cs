using System.Xml.Linq;
using CanDoIt.TestStudio.Core.Theming;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Verifies that the theme dictionaries honour Stage 5.1 - specifically §1 ("themes differ
/// only in colour") and §14 (the canonical token list).
/// </summary>
/// <remarks>
/// These are the tests that turn the design system from a document into a contract. Without
/// them, a token added to Dark and forgotten in Light ships as a missing-resource exception
/// that only appears when a user switches theme - late, and in front of someone.
/// </remarks>
public sealed class DesignTokenTests
{
    private static readonly XNamespace Xaml = "http://schemas.microsoft.com/winfx/2006/xaml";

    /// <summary>Every <c>x:Key</c> declared by a resource dictionary file.</summary>
    private static HashSet<string> KeysIn(string fileName)
    {
        XDocument document = XDocument.Load(RepositoryLayout.ThemeFile(fileName));

        return document
            .Descendants()
            .Select(element => element.Attribute(Xaml + "Key")?.Value)
            .Where(key => key is not null)
            .Select(key => key!)
            .ToHashSet(StringComparer.Ordinal);
    }

    /// <summary>Local names of every element that declares an <c>x:Key</c>.</summary>
    private static IEnumerable<string> KeyedElementNamesIn(string fileName)
    {
        XDocument document = XDocument.Load(RepositoryLayout.ThemeFile(fileName));

        return document
            .Descendants()
            .Where(element => element.Attribute(Xaml + "Key") is not null)
            .Select(element => element.Name.LocalName);
    }

    [Fact]
    public void Dark_and_light_declare_identical_key_sets()
    {
        HashSet<string> dark = KeysIn("Theme.Dark.xaml");
        HashSet<string> light = KeysIn("Theme.Light.xaml");

        // Reported as two explicit differences rather than a set comparison, because
        // "expected 30 got 29" tells a maintainer nothing about WHICH token they forgot.
        Assert.True(
            dark.SetEquals(light),
            $"Themes must declare the same tokens (Stage 5.1 §1).{Environment.NewLine}" +
            $"Missing from Light: {string.Join(", ", dark.Except(light).OrderBy(k => k))}{Environment.NewLine}" +
            $"Missing from Dark:  {string.Join(", ", light.Except(dark).OrderBy(k => k))}");
    }

    [Theory]
    [InlineData("Theme.Dark.xaml")]
    [InlineData("Theme.Light.xaml")]
    public void Theme_declares_every_colour_token(string fileName)
    {
        HashSet<string> declared = KeysIn(fileName);
        string[] missing = DesignTokens.ColourTokens.Where(t => !declared.Contains(t)).ToArray();

        Assert.True(
            missing.Length == 0,
            $"{fileName} is missing tokens required by Stage 5.1 §14: {string.Join(", ", missing)}");
    }

    [Fact]
    public void Shared_dictionary_declares_every_shared_token()
    {
        HashSet<string> declared = KeysIn("Tokens.Shared.xaml");
        string[] missing = DesignTokens.SharedTokens.Where(t => !declared.Contains(t)).ToArray();

        Assert.True(
            missing.Length == 0,
            $"Tokens.Shared.xaml is missing tokens required by Stage 5.1 §14: {string.Join(", ", missing)}");
    }

    /// <summary>
    /// The shared dictionary must contain no colours.
    /// </summary>
    /// <remarks>
    /// This is the test that makes "themes differ only in colour" structural. Geometry lives
    /// in a file that is never swapped; if a colour leaks in here it becomes theme-invariant
    /// and one theme silently renders it wrong. Conversely §5 keeps geometry out of the
    /// theme files, so switching cannot move anything.
    /// </remarks>
    [Fact]
    public void Shared_dictionary_contains_no_colours()
    {
        string[] colourElements = KeyedElementNamesIn("Tokens.Shared.xaml")
            .Where(name => name.Contains("Brush", StringComparison.Ordinal) ||
                           name == "Color")
            .Distinct()
            .ToArray();

        Assert.True(
            colourElements.Length == 0,
            "Tokens.Shared.xaml must contain no colours - geometry only (Stage 5.1 §1). " +
            $"Found: {string.Join(", ", colourElements)}");
    }

    /// <summary>The theme dictionaries must contain nothing but colours.</summary>
    [Theory]
    [InlineData("Theme.Dark.xaml")]
    [InlineData("Theme.Light.xaml")]
    public void Theme_contains_only_colours(string fileName)
    {
        string[] nonColourElements = KeyedElementNamesIn(fileName)
            .Where(name => !name.Contains("Brush", StringComparison.Ordinal) && name != "Color")
            .Distinct()
            .ToArray();

        Assert.True(
            nonColourElements.Length == 0,
            $"{fileName} must contain colours only; geometry belongs in Tokens.Shared.xaml " +
            $"so that switching theme cannot alter layout (Stage 5.1 §1). " +
            $"Found: {string.Join(", ", nonColourElements)}");
    }

    /// <summary>
    /// Status tints must be the documented 12% alpha, not an eyeballed second colour.
    /// </summary>
    [Theory]
    [InlineData("Theme.Dark.xaml")]
    [InlineData("Theme.Light.xaml")]
    public void Status_tints_use_twelve_percent_alpha(string fileName)
    {
        XDocument document = XDocument.Load(RepositoryLayout.ThemeFile(fileName));

        string[] offenders = document
            .Descendants()
            .Where(e => e.Attribute(Xaml + "Key")?.Value.EndsWith(".tint", StringComparison.Ordinal) == true)
            .Select(e => new
            {
                Key = e.Attribute(Xaml + "Key")!.Value,
                Colour = e.Attribute("Color")?.Value ?? string.Empty
            })
            // 0x1F of 0xFF is 12.2% - the documented tint alpha (Stage 5.1 §2).
            .Where(t => !t.Colour.StartsWith("#1F", StringComparison.OrdinalIgnoreCase))
            .Select(t => $"{t.Key}={t.Colour}")
            .ToArray();

        Assert.True(
            offenders.Length == 0,
            $"Tints must be their base hue at 12% alpha (#1F...): {string.Join(", ", offenders)}");
    }
}
