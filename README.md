# CanDoIt — Unit-Test Engine & Studio

A commercial-grade unit-testing tool for embedded C (a VectorCAST / Tessy / LDRA-class
tool), built on a native C++ analysis-and-generation engine with a WPF desktop front end.
Targets the TASKING TriCore toolchain; currently validated end-to-end on GCC.

The engine parses C, analyses it, generates a lean and *complete* test suite, compiles and
runs it against a real backend, and measures source-level coverage — all driven from a
compiler **profile** so the parser stays compiler-independent.

## Repository layout

| Path | What it is |
|------|------------|
| `native/` | The C++ engine (frozen milestones M0–M18): Frontend, Semantic, Analysis, Strategy, Generation, TestGen, TestModel, Coverage, Expansion, Selection, Reporting, Execution, plus `Engine` (ABI façade), `EngineCli`, and `NativeTests`. |
| `managed/` | .NET side: `CanDoIt.Engine.Interop` (P/Invoke over the ABI) and `TestStudio` (WPF desktop app — the current UI). |
| `corpus/cdi_corpus/` | A purpose-built, GCC-compilable C corpus (data structures, function pointers, an overflow guard, etc.) used to validate generation and coverage. Includes `GROUND_TRUTH.md` and per-function validation notes. |
| `Architecture/`, `EngineeringContracts/`, `InternalDataModel/`, `CompilerProfiles/` | Design docs, ADRs, and the compiler-profile knowledge base. |
| `docs/session-memory/` | A snapshot of the development memory — milestone state, roadmap, and working conventions — so a fresh clone carries the full "where we stopped" context. |

## Building

### Native engine (C++, x64)

Uses MSBuild via the VS 2022 developer environment (no `.sln`; build the `.vcxproj` you need
— project references pull in dependencies):

```bat
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
cd native
msbuild EngineCli\EngineCli.vcxproj  /p:Configuration=Debug /p:Platform=x64
msbuild NativeTests\NativeTests.vcxproj /p:Configuration=Debug /p:Platform=x64
build\Debug\NativeTests.exe        :: run the engine test suite
```

### Managed app (.NET 8, WPF)

```bat
cd managed\TestStudio
dotnet build CanDoIt.TestStudio.sln -c Debug
dotnet test  CanDoIt.TestStudio.sln -c Debug
```

The native build drops `Engine.dll` into `native/build/Debug/`; copy it next to the managed
app's binary (the Interop layer loads `Engine.dll` by name) when running the desktop tool.

## Trying the engine on the corpus

With a GCC (MinGW-w64) `gcc` on `PATH`:

```bash
# Generate, compile, run, and measure coverage for one function:
native/build/Debug/EngineCli.exe gentests <out_dir> corpus/cdi_corpus/src/command.c handle_add \
    --coverage --backend gcc -I corpus/cdi_corpus/include
```

`handle_add` is the worked example: a small function with a NULL guard and an
overflow guard on a *sum of two inputs*. The engine generates a lean suite that reaches
**100 % statement / decision / branch / condition** coverage — including the overflow branch,
which requires driving two inputs together (a single-input test can never cross it).

## Resuming development

Start with `docs/session-memory/MEMORY.md` — it indexes the milestone notes (engine state,
roadmap, and conventions). The most recent work: generation now deduplicates redundant tests
and closes compound-boundary coverage gaps via combination reasoning; see the `project_m*`
notes and `Architecture/`.
