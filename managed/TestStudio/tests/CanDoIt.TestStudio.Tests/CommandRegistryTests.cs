using System.Windows.Input;
using CanDoIt.TestStudio.Core.Commands;
using CanDoIt.TestStudio.Services.Commands;
using CanDoIt.TestStudio.ViewModels.Commands;
using CommunityToolkit.Mvvm.Input;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies the "one definition per command" contract (Stage 5.1 §6).</summary>
public sealed class CommandRegistryTests
{
    private static IAppCommand Command(string id) =>
        new AppCommand(id, $"text-{id}", new RelayCommand(() => { }));

    [Fact]
    public void Registration_preserves_order()
    {
        var registry = new CommandRegistry();
        registry.Register(Command("a"));
        registry.Register(Command("b"));
        registry.Register(Command("c"));

        // Menus and the palette present commands in a deliberate order, so enumeration
        // order must be registration order, not hash order.
        Assert.Equal(new[] { "a", "b", "c" }, registry.All.Select(c => c.Id));
    }

    [Fact]
    public void Duplicate_id_is_rejected_loudly()
    {
        var registry = new CommandRegistry();
        registry.Register(Command("dup"));

        // Two definitions of one action is the exact divergence the registry prevents;
        // it must fail rather than silently keep one.
        Assert.Throws<InvalidOperationException>(() => registry.Register(Command("dup")));
    }

    [Fact]
    public void Find_returns_null_for_unknown_id()
    {
        var registry = new CommandRegistry();
        Assert.Null(registry.Find("missing"));
    }
}
