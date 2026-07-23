using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Services.Documents;
using CanDoIt.TestStudio.ViewModels.Documents;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies the shell's document factory and the Welcome document's contract.</summary>
public sealed class ShellDocumentFactoryTests
{
    private static ShellDocumentFactory NewFactory(Action? onCreate = null) =>
        new(() =>
        {
            onCreate?.Invoke();
            return new WelcomeDocumentViewModel();
        });

    [Fact]
    public void Creates_only_the_kinds_it_owns()
    {
        ShellDocumentFactory factory = NewFactory();

        Assert.True(factory.CanCreate(DocumentKind.Welcome));
        Assert.False(factory.CanCreate(DocumentKind.TestEditor));
        Assert.False(factory.CanCreate(DocumentKind.FunctionSource));
    }

    [Fact]
    public void Creating_an_unowned_kind_throws_rather_than_returning_null()
    {
        ShellDocumentFactory factory = NewFactory();

        // A null return would surface as an empty tab far from the cause.
        Assert.Throws<ArgumentOutOfRangeException>(
            () => factory.Create(DocumentKey.FunctionSource("a.c")));
    }

    [Fact]
    public void Welcome_is_read_only_and_never_dirty()
    {
        var welcome = new WelcomeDocumentViewModel();

        // Invariant 12: read-only documents expose no save path at all.
        Assert.False(welcome.CanSave);
        Assert.False(welcome.IsDirty);
        Assert.Equal(DocumentKey.Welcome, welcome.Key);
    }

    [Fact]
    public void Reopening_Welcome_after_closing_produces_a_fresh_document()
    {
        int created = 0;
        var manager = new DocumentManager([NewFactory(() => created++)], new AlwaysAllowCloseGuard());

        manager.Open(DocumentKey.Welcome, OpenMode.Pinned);
        manager.Close(DocumentKey.Welcome);
        manager.Open(DocumentKey.Welcome, OpenMode.Pinned);

        // Stage 9 §2.2: a reopened document carries no state from the closed one.
        Assert.Equal(2, created);
        Assert.Single(manager.Documents);
    }

    [Fact]
    public void Welcome_is_a_singleton_while_open()
    {
        int created = 0;
        var manager = new DocumentManager([NewFactory(() => created++)], new AlwaysAllowCloseGuard());

        manager.Open(DocumentKey.Welcome, OpenMode.Pinned);
        manager.Open(DocumentKey.Welcome, OpenMode.Pinned);

        Assert.Equal(1, created);
        Assert.Single(manager.Documents);
    }
}
