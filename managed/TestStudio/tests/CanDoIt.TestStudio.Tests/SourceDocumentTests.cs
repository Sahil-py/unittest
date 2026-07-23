using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Services.Documents;
using CanDoIt.TestStudio.Services.Workspace;
using CanDoIt.TestStudio.ViewModels.Documents;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies source-document creation, identity reuse, and multiple open files.</summary>
public sealed class SourceDocumentTests : IDisposable
{
    private readonly string _root =
        Path.Combine(Path.GetTempPath(), "candoit-src-" + Guid.NewGuid().ToString("N"));

    private readonly WorkspaceService _workspace = new();
    private readonly SourceDocumentFactory _factory;
    private readonly DocumentManager _documents;

    public SourceDocumentTests()
    {
        Directory.CreateDirectory(_root);
        File.WriteAllText(Path.Combine(_root, "a.c"), "int a(void){return 1;}");
        File.WriteAllText(Path.Combine(_root, "b.c"), "int b(void){return 2;}");
        _workspace.Open(_root);

        _factory = new SourceDocumentFactory(_workspace);
        _documents = new DocumentManager([_factory], new AlwaysAllowCloseGuard());
    }

    public void Dispose()
    {
        if (Directory.Exists(_root))
        {
            Directory.Delete(_root, recursive: true);
        }
    }

    private DocumentKey KeyFor(string file) => DocumentKey.FunctionSource(Path.Combine(_root, file));

    [Fact]
    public void The_factory_owns_only_source_documents()
    {
        Assert.True(_factory.CanCreate(DocumentKind.FunctionSource));
        Assert.False(_factory.CanCreate(DocumentKind.Welcome));
        Assert.False(_factory.CanCreate(DocumentKind.TestEditor));
    }

    [Fact]
    public void Creating_a_source_document_loads_the_real_file_contents()
    {
        var doc = (SourceDocumentViewModel)_factory.Create(KeyFor("a.c"));

        Assert.Equal("a.c", doc.Title);
        Assert.Contains("int a", doc.Text);
        Assert.False(doc.CanSave);
        Assert.False(doc.IsDirty);
    }

    [Fact]
    public void Opening_the_same_file_twice_reuses_one_document()
    {
        _documents.Open(KeyFor("a.c"), OpenMode.Pinned);
        _documents.Open(KeyFor("a.c"), OpenMode.Pinned);

        // DocumentManager dedupes by DocumentKey, so the same file is one tab.
        Assert.Single(_documents.Documents);
    }

    [Fact]
    public void Opening_two_files_produces_two_documents()
    {
        _documents.Open(KeyFor("a.c"), OpenMode.Pinned);
        _documents.Open(KeyFor("b.c"), OpenMode.Pinned);

        Assert.Equal(2, _documents.Documents.Count);
    }

    [Fact]
    public void The_same_file_in_different_case_is_the_same_document()
    {
        // Windows paths are case-insensitive; identity must not create a duplicate tab.
        _documents.Open(DocumentKey.FunctionSource(Path.Combine(_root, "a.c")), OpenMode.Pinned);
        _documents.Open(DocumentKey.FunctionSource(Path.Combine(_root, "A.C")), OpenMode.Pinned);

        Assert.Single(_documents.Documents);
    }

    [Fact]
    public void A_key_the_workspace_cannot_resolve_opens_a_graceful_not_available_document()
    {
        var doc = (SourceDocumentViewModel)_factory.Create(DocumentKey.FunctionSource("nowhere/ghost.c"));

        // No throw; the document explains itself rather than failing to open.
        Assert.Contains("no longer available", doc.Text);
    }
}
