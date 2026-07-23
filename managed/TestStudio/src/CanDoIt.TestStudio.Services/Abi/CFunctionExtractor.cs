using System.Text;
using System.Text.RegularExpressions;
using CanDoIt.TestStudio.Core.Abi;

namespace CanDoIt.TestStudio.Services.Abi;

/// <summary>
/// Finds C function declarations and definitions in a source file.
/// </summary>
/// <remarks>
/// <para>
/// A deliberately small, self-contained scanner - no compiler front end, no external parser. It
/// blanks comments, literals and preprocessor lines (preserving offsets so line numbers stay
/// exact), then matches <c>&lt;return-type&gt; &lt;name&gt;(&lt;params&gt;)</c> followed by
/// <c>{</c> or <c>;</c>.
/// </para>
/// <para>
/// KNOWN LIMITS, stated honestly rather than hidden: parameter lists containing nested
/// parentheses (function pointers) are skipped, and K&amp;R-style definitions are not recognised.
/// Being read-only foundation, an under-report is safe - a later engine-backed provider replaces
/// this behind <see cref="IAbiProvider"/> without any consumer changing.
/// </para>
/// </remarks>
public static class CFunctionExtractor
{
    /// <summary>Tokens that, if they appear in the "return type", mean this is not a declaration.</summary>
    private static readonly HashSet<string> NotTypes = new(StringComparer.Ordinal)
    {
        "return", "sizeof", "if", "else", "while", "for", "switch", "case", "goto", "do", "break",
        "continue", "typedef",
    };

    private static readonly Regex FunctionPattern = new(
        @"(?<ret>[A-Za-z_][A-Za-z0-9_\s\*&]*?)\s*\b(?<name>[A-Za-z_][A-Za-z0-9_]*)\s*\((?<params>[^()]*)\)\s*(?<term>[{;])",
        RegexOptions.Compiled);

    private static readonly Regex ParameterPattern = new(
        @"^(?<type>.*?)(?<name>[A-Za-z_][A-Za-z0-9_]*)\s*(?<arr>(\[[^\]]*\])*)\s*$",
        RegexOptions.Compiled);

    private static readonly Regex Whitespace = new(@"\s+", RegexOptions.Compiled);

    /// <summary>Extracts every function found in <paramref name="code"/>, in source order.</summary>
    public static IReadOnlyList<IFunctionSymbol> Extract(string code, string filePath)
    {
        if (string.IsNullOrEmpty(code))
        {
            return [];
        }

        string scannable = Blank(code);
        var found = new List<IFunctionSymbol>();

        foreach (Match match in FunctionPattern.Matches(scannable))
        {
            string returnType = Collapse(match.Groups["ret"].Value);
            if (returnType.Length == 0 || returnType.Split(' ').Any(NotTypes.Contains))
            {
                continue;   // a control-flow statement or a call, not a declaration
            }

            found.Add(new FunctionSymbol(
                match.Groups["name"].Value,
                returnType,
                ParseParameters(match.Groups["params"].Value),
                new SourceLocation(filePath, LineOf(scannable, match.Index))));
        }

        return found;
    }

    /// <summary>Splits a parameter list into typed parameters.</summary>
    private static IReadOnlyList<IParameterSymbol> ParseParameters(string raw)
    {
        string all = Collapse(raw);
        if (all.Length == 0 || all == "void")
        {
            return [];
        }

        var parameters = new List<IParameterSymbol>();
        foreach (string part in all.Split(','))
        {
            string text = part.Trim();
            if (text.Length == 0)
            {
                continue;
            }

            if (text == "...")
            {
                parameters.Add(new ParameterSymbol("...", string.Empty));
                continue;
            }

            Match m = ParameterPattern.Match(text);
            string type = m.Success ? Collapse(m.Groups["type"].Value) : string.Empty;

            // A trailing identifier is the parameter NAME only if a type precedes it; otherwise
            // the whole text is an unnamed type, as in "int" or "const char *".
            parameters.Add(type.Length > 0
                ? new ParameterSymbol(type + m.Groups["arr"].Value, m.Groups["name"].Value)
                : new ParameterSymbol(text, string.Empty));
        }

        return parameters;
    }

    /// <summary>The 1-based line containing <paramref name="index"/>.</summary>
    private static int LineOf(string text, int index)
    {
        int line = 1;
        for (int i = 0; i < index && i < text.Length; i++)
        {
            if (text[i] == '\n')
            {
                line++;
            }
        }

        return line;
    }

    private static string Collapse(string value) => Whitespace.Replace(value, " ").Trim();

    /// <summary>
    /// Replaces comments, literals and preprocessor lines with spaces, preserving length and
    /// newlines so every offset still maps to its original line.
    /// </summary>
    private static string Blank(string code)
    {
        var result = new StringBuilder(code.Length);
        bool atLineStart = true;
        int i = 0;

        while (i < code.Length)
        {
            char c = code[i];

            if (atLineStart && c == '#')
            {
                // A preprocessor directive, including backslash continuations.
                bool continues;
                do
                {
                    continues = false;
                    while (i < code.Length && code[i] != '\n')
                    {
                        if (!char.IsWhiteSpace(code[i]))
                        {
                            continues = code[i] == '\\';
                        }

                        result.Append(' ');
                        i++;
                    }

                    if (continues && i < code.Length)
                    {
                        result.Append('\n');
                        i++;
                    }
                }
                while (continues && i < code.Length);
                continue;
            }

            if (c == '/' && i + 1 < code.Length && code[i + 1] == '/')
            {
                while (i < code.Length && code[i] != '\n')
                {
                    result.Append(' ');
                    i++;
                }

                continue;
            }

            if (c == '/' && i + 1 < code.Length && code[i + 1] == '*')
            {
                result.Append("  ");
                i += 2;
                while (i < code.Length && !(code[i] == '*' && i + 1 < code.Length && code[i + 1] == '/'))
                {
                    result.Append(code[i] == '\n' ? '\n' : ' ');
                    i++;
                }

                if (i < code.Length)
                {
                    result.Append("  ");
                    i += 2;
                }

                continue;
            }

            if (c is '"' or '\'')
            {
                char quote = c;
                result.Append(' ');
                i++;
                while (i < code.Length && code[i] != quote)
                {
                    if (code[i] == '\\' && i + 1 < code.Length)
                    {
                        result.Append("  ");
                        i += 2;
                        continue;
                    }

                    result.Append(code[i] == '\n' ? '\n' : ' ');
                    i++;
                }

                if (i < code.Length)
                {
                    result.Append(' ');
                    i++;
                }

                continue;
            }

            result.Append(c);
            atLineStart = c == '\n' || (atLineStart && char.IsWhiteSpace(c));
            i++;
        }

        return result.ToString();
    }
}
