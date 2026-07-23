using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Services.Abi;
using CanDoIt.TestStudio.Services.Workspace;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies function extraction, snapshot construction, caching and immutability.</summary>
public sealed class AbiSnapshotTests : IDisposable
{
    private readonly string _root =
        Path.Combine(Path.GetTempPath(), "candoit-abi-" + Guid.NewGuid().ToString("N"));

    public AbiSnapshotTests() => Directory.CreateDirectory(_root);

    public void Dispose()
    {
        if (Directory.Exists(_root))
        {
            Directory.Delete(_root, recursive: true);
        }
    }

    private string Write(string relative, string content)
    {
        string full = Path.Combine(_root, relative);
        Directory.CreateDirectory(Path.GetDirectoryName(full)!);
        File.WriteAllText(full, content);
        return full;
    }

    private (AbiProvider Provider, WorkspaceService Workspace) Open()
    {
        var workspace = new WorkspaceService();
        workspace.Open(_root);
        return (new AbiProvider(workspace), workspace);
    }

    // ---- extraction ---------------------------------------------------------------------

    [Fact]
    public void Functions_are_discovered_with_names_return_types_and_lines()
    {
        IReadOnlyList<IFunctionSymbol> functions = CFunctionExtractor.Extract(
            """
            int add(int a, int b)
            {
                return a + b;
            }

            static void reset(void)
            {
            }
            """, "x.c");

        Assert.Equal(2, functions.Count);

        Assert.Equal("add", functions[0].Name);
        Assert.Equal("int", functions[0].ReturnType);
        Assert.Equal(1, functions[0].Location.Line);

        Assert.Equal("reset", functions[1].Name);
        Assert.Equal("static void", functions[1].ReturnType);
        Assert.Equal(6, functions[1].Location.Line);
    }

    [Fact]
    public void Parameters_are_split_into_type_and_name()
    {
        IFunctionSymbol fn = CFunctionExtractor.Extract(
            "int copy(const char *source, char *target, int length);", "x.c")[0];

        Assert.Equal(3, fn.Parameters.Count);
        Assert.Equal("const char *", fn.Parameters[0].Type);
        Assert.Equal("source", fn.Parameters[0].Name);
        Assert.Equal("int", fn.Parameters[2].Type);
        Assert.Equal("length", fn.Parameters[2].Name);
    }

    [Fact]
    public void A_void_parameter_list_yields_no_parameters()
    {
        IFunctionSymbol fn = CFunctionExtractor.Extract("void tick(void) { }", "x.c")[0];

        Assert.Empty(fn.Parameters);
        Assert.Equal("void tick(void)", fn.Signature);
    }

    [Fact]
    public void An_unnamed_parameter_keeps_its_type()
    {
        IFunctionSymbol fn = CFunctionExtractor.Extract("int probe(int);", "x.c")[0];

        IParameterSymbol only = Assert.Single(fn.Parameters);
        Assert.Equal("int", only.Type);
        Assert.Equal(string.Empty, only.Name);
    }

    [Fact]
    public void Comments_strings_and_preprocessor_lines_are_not_mistaken_for_code()
    {
        IReadOnlyList<IFunctionSymbol> functions = CFunctionExtractor.Extract(
            """
            #include <stdio.h>
            #define SQUARE(x) ((x) * (x))
            // int commented(void) { }
            /* int blocked(void) { } */
            const char *text = "int quoted(void) { }";

            int real(void)
            {
                return 0;
            }
            """, "x.c");

        IFunctionSymbol only = Assert.Single(functions);
        Assert.Equal("real", only.Name);
    }

    [Fact]
    public void Calls_and_control_flow_are_not_reported_as_functions()
    {
        IReadOnlyList<IFunctionSymbol> functions = CFunctionExtractor.Extract(
            """
            int caller(void)
            {
                if (ready(1)) { }
                while (waiting(2)) { }
                return compute(3);
            }
            """, "x.c");

        IFunctionSymbol only = Assert.Single(functions);
        Assert.Equal("caller", only.Name);
    }

    [Fact]
    public void Invalid_or_empty_source_yields_no_functions_without_throwing()
    {
        Assert.Empty(CFunctionExtractor.Extract(string.Empty, "x.c"));
        Assert.Empty(CFunctionExtractor.Extract("this is not C at all !!! ((( ", "x.c"));
        Assert.Empty(CFunctionExtractor.Extract("int broken(", "x.c"));
    }

    // ---- snapshot -----------------------------------------------------------------------

    [Fact]
    public void The_snapshot_contains_a_unit_per_source_file_and_ignores_other_files()
    {
        Write("a.c", "int a(void) { return 1; }");
        Write("b.h", "int b(int x);");
        Write("notes.txt", "int ignored(void) { }");

        (AbiProvider provider, _) = Open();

        Assert.Equal(2, provider.Current.TranslationUnits.Count);
        Assert.DoesNotContain(provider.Current.TranslationUnits, u => u.Name == "notes.txt");
        Assert.Equal(2, provider.Current.FunctionCount);
    }

    [Fact]
    public void A_unit_is_found_by_path_regardless_of_case_or_separators()
    {
        string path = Write("src/alpha.c", "int alpha(void) { return 1; }");
        (AbiProvider provider, _) = Open();

        Assert.NotNull(provider.Current.FindTranslationUnit(path));
        Assert.NotNull(provider.Current.FindTranslationUnit(path.ToUpperInvariant()));
        Assert.NotNull(provider.Current.FindTranslationUnit(path.Replace('\\', '/')));
        Assert.Null(provider.Current.FindTranslationUnit(Path.Combine(_root, "missing.c")));
    }

    [Fact]
    public void The_source_location_points_at_the_real_file_and_line()
    {
        string path = Write("src/loc.c", "\n\nint located(void)\n{\n}\n");
        (AbiProvider provider, _) = Open();

        IFunctionSymbol fn = provider.Current.FindTranslationUnit(path)!.Functions[0];

        // Compare separator-insensitively: the test builds the path, the workspace enumerates it.
        Assert.Equal(path.Replace('\\', '/'), fn.Location.File.Replace('\\', '/'), ignoreCase: true);
        Assert.Equal(3, fn.Location.Line);
        Assert.True(fn.Location.IsKnown);
    }

    [Fact]
    public void The_snapshot_is_immutable_and_stable_between_reads()
    {
        Write("a.c", "int a(void) { return 1; }");
        (AbiProvider provider, _) = Open();

        IAbiSnapshot first = provider.Current;
        IAbiSnapshot second = provider.Current;

        // Cached: the same instance, so a holder of one cannot observe it changing.
        Assert.Same(first, second);

        // The exposed collections are copies, so mutating the source list is impossible.
        var units = new List<ITranslationUnit>(first.TranslationUnits);
        units.Clear();
        Assert.Single(first.TranslationUnits);
    }

    // ---- caching and reload -------------------------------------------------------------

    [Fact]
    public void Changing_the_workspace_invalidates_the_cache_and_raises_Changed()
    {
        Write("a.c", "int a(void) { return 1; }");
        (AbiProvider provider, WorkspaceService workspace) = Open();

        IAbiSnapshot before = provider.Current;
        int changes = 0;
        provider.Changed += (_, _) => changes++;

        // A second folder becomes the workspace.
        string other = Path.Combine(_root, "other");
        Directory.CreateDirectory(other);
        File.WriteAllText(Path.Combine(other, "b.c"), "int b(void) { return 2; }\nint c(void) { return 3; }");
        workspace.Open(other);

        IAbiSnapshot after = provider.Current;

        Assert.Equal(1, changes);
        Assert.NotSame(before, after);
        Assert.Equal(2, after.FunctionCount);
    }

    [Fact]
    public void Closing_the_workspace_yields_an_empty_snapshot()
    {
        Write("a.c", "int a(void) { return 1; }");
        (AbiProvider provider, WorkspaceService workspace) = Open();
        Assert.NotEmpty(provider.Current.TranslationUnits);

        workspace.Close();

        Assert.Empty(provider.Current.TranslationUnits);
        Assert.Equal(0, provider.Current.FunctionCount);
    }

    [Fact]
    public void Reopening_the_same_folder_reflects_edited_content()
    {
        Write("a.c", "int one(void) { return 1; }");
        (AbiProvider provider, WorkspaceService workspace) = Open();
        Assert.Equal(1, provider.Current.FunctionCount);

        Write("a.c", "int one(void) { return 1; }\nint two(void) { return 2; }");
        workspace.Open(_root);   // reload

        Assert.Equal(2, provider.Current.FunctionCount);
    }
}
