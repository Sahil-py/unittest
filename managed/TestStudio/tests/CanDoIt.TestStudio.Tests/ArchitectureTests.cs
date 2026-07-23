using System.Reflection;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Enforces the Architecture Commandments (Stage 7 §11) that can be checked mechanically.
/// </summary>
/// <remarks>
/// <para>
/// Stage 7 placed these in Phase 1 rather than Phase 6 for a specific reason: its Technical
/// Debt Assessment predicted layer erosion as "high likelihood", and every prediction in
/// that table describes a shortcut that is invisible in review but obvious to a test. The
/// rules are cheapest to enforce while there is nothing to fix.
/// </para>
/// <para>
/// Several of these assert something currently trivial - Core genuinely has no dependencies
/// yet. That is the point. They are guards placed BEFORE the violation, so the build fails
/// on the commit that introduces it rather than six months later when it is load-bearing.
/// </para>
/// </remarks>
public sealed class ArchitectureTests
{
    private static readonly Assembly Core =
        typeof(Core.Theming.ThemeVariant).Assembly;

    private static readonly Assembly ViewModels =
        Assembly.Load("CanDoIt.TestStudio.ViewModels");

    private static readonly Assembly Services =
        Assembly.Load("CanDoIt.TestStudio.Services");

    /// <summary>Assembly names that mean "this code depends on WPF".</summary>
    private static readonly string[] WpfAssemblies =
    [
        "PresentationFramework",
        "PresentationCore",
        "WindowsBase",
        "System.Xaml"
    ];

    /// <summary>
    /// Commandment 3: Core references nothing.
    /// </summary>
    /// <remarks>
    /// Core is the shared vocabulary of ViewModels and Services and the seam that lets
    /// either be faked. A dependency here becomes mandatory for every consumer and closes
    /// that seam - which is why the rule is "nothing", not "nothing heavy".
    /// </remarks>
    [Fact]
    public void Core_references_only_the_base_framework()
    {
        string[] offenders = Core
            .GetReferencedAssemblies()
            .Select(a => a.Name ?? string.Empty)
            .Where(name => !IsBaseFramework(name))
            .ToArray();

        Assert.True(
            offenders.Length == 0,
            $"Core must reference nothing outside the base framework (Commandment 3). " +
            $"Found: {string.Join(", ", offenders)}");
    }

    /// <summary>
    /// Commandment 1: no ViewModel references a View - enforced here as "no WPF at all".
    /// </summary>
    /// <remarks>
    /// The ViewModels project targets net8.0 rather than net8.0-windows, so WPF cannot be
    /// referenced even deliberately. This test guards the TARGET FRAMEWORK choice: if
    /// someone widens it to net8.0-windows to solve an immediate problem, the compiler
    /// stops objecting and only this test remains.
    /// </remarks>
    [Fact]
    public void ViewModels_do_not_reference_WPF()
    {
        string[] offenders = ViewModels
            .GetReferencedAssemblies()
            .Select(a => a.Name ?? string.Empty)
            .Where(name => WpfAssemblies.Contains(name, StringComparer.OrdinalIgnoreCase))
            .ToArray();

        Assert.True(
            offenders.Length == 0,
            $"ViewModels must not reference WPF (Commandment 1). Found: {string.Join(", ", offenders)}");
    }

    /// <summary>Commandment: Services never references Views, and today needs no WPF either.</summary>
    [Fact]
    public void Services_do_not_reference_WPF()
    {
        string[] offenders = Services
            .GetReferencedAssemblies()
            .Select(a => a.Name ?? string.Empty)
            .Where(name => WpfAssemblies.Contains(name, StringComparer.OrdinalIgnoreCase))
            .ToArray();

        Assert.True(
            offenders.Length == 0,
            "Services must not reference WPF. Presentation infrastructure that needs the " +
            $"Application object belongs in the app project. Found: {string.Join(", ", offenders)}");
    }

    /// <summary>
    /// Commandment 2: no <c>DllImport</c> outside CanDoIt.Engine.Interop.
    /// </summary>
    /// <remarks>
    /// <para>
    /// This is the rule the interop project's own header calls the ten-year insurance
    /// policy, and it has already paid out once: because every P/Invoke was isolated in a
    /// single multi-targeted assembly, Test Studio references the engine binding on .NET 8
    /// with no port at all.
    /// </para>
    /// <para>
    /// Checks <see cref="MethodAttributes.PinvokeImpl"/> rather than looking for the
    /// attribute, so source-generated <c>[LibraryImport]</c> is caught as well - the modern
    /// form of the same mistake.
    /// </para>
    /// </remarks>
    [Theory]
    [InlineData("CanDoIt.TestStudio.Core")]
    [InlineData("CanDoIt.TestStudio.ViewModels")]
    [InlineData("CanDoIt.TestStudio.Services")]
    public void No_platform_invoke_outside_the_interop_assembly(string assemblyName)
    {
        Assembly assembly = Assembly.Load(assemblyName);

        string[] offenders = assembly
            .GetTypes()
            .SelectMany(type => type.GetMethods(
                BindingFlags.Public | BindingFlags.NonPublic |
                BindingFlags.Static | BindingFlags.Instance | BindingFlags.DeclaredOnly))
            .Where(method => method.Attributes.HasFlag(MethodAttributes.PinvokeImpl))
            .Select(method => $"{method.DeclaringType?.FullName}.{method.Name}")
            .ToArray();

        Assert.True(
            offenders.Length == 0,
            $"{assemblyName} must contain no P/Invoke; all native access belongs to " +
            $"CanDoIt.Engine.Interop (Commandment 2). Found: {string.Join(", ", offenders)}");
    }

    /// <summary>
    /// Recognises assemblies that ship with the runtime, as opposed to ones we chose.
    /// </summary>
    private static bool IsBaseFramework(string assemblyName) =>
        assemblyName is "System.Runtime" or "System.Private.CoreLib" or "netstandard" ||
        assemblyName.StartsWith("System.", StringComparison.Ordinal) ||
        assemblyName.StartsWith("Microsoft.CSharp", StringComparison.Ordinal);
}
