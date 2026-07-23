using System;
using System.IO;
using CanDoIt.Engine.Interop;

// M18A verification: drive the managed interop -> native engine exactly as the landing-page
// gateway will, and print the real engine information. Exit code 0 = the UI<->engine boundary works.
internal static class Program
{
    private static int Main()
    {
        Console.WriteLine("== CanDoIt M18A - Engine Gateway communication check ==\n");

        // 1. Handshake (the first thing the gateway does).
        AbiVersion abi = CandoItEngine.GetAbiVersion();
        Console.WriteLine($"ABI reported by Engine.dll : {abi}  (compatible: {abi.IsCompatible})");
        if (!abi.IsCompatible) { Console.Error.WriteLine("ABI incompatible."); return 2; }

        using CandoItEngine engine = CandoItEngine.Create();

        // 2. Engine information + readiness.
        EngineInfo info = engine.GetInfo();
        Console.WriteLine($"Engine ready               : {info.Ready}");
        Console.WriteLine($"Engine version             : {info.EngineVersion} ({info.BuildConfig})");
        Console.WriteLine($"ABI                        : {info.AbiMajor}.{info.AbiMinor}");
        Console.WriteLine($"Profiles / Backends        : {info.ProfileCount} / {info.BackendCount}\n");

        // 3. Compiler profiles.
        Console.WriteLine("Compiler profiles:");
        foreach (CompilerProfile p in engine.GetCompilerProfiles())
            Console.WriteLine($"  - {p.Id,-16} {p.Name}");

        // 4. Execution backends (M17 platform).
        Console.WriteLine("\nExecution backends:");
        foreach (ExecutionBackend b in engine.GetExecutionBackends())
            Console.WriteLine($"  - {b.Id,-12} available={b.Available,-5} caps=[{b.Capabilities}]  {b.Version}");

        // 5. Project create entry point.
        Console.WriteLine("\nProject entry points:");
        using (EngineProject proj = engine.CreateProject("Steering_Angle_Sensor", "sas.c"))
        {
            ProjectInfo pi = proj.GetInfo();
            Console.WriteLine($"  create -> '{pi.Name}' (source={pi.SourceUnit}, cases={pi.CaseCount}, schema v{pi.SchemaVersion})");
        }

        // 6. Project open entry point (against a persisted project if one exists).
        string sample = Path.Combine(Path.GetTempPath(), "cdi_m18_open.json");
        if (File.Exists(sample))
        {
            using EngineProject opened = engine.OpenProject(sample);
            ProjectInfo pi = opened.GetInfo();
            Console.WriteLine($"  open   -> '{pi.Name}' (cases={pi.CaseCount}, requirements={pi.RequirementCount})");
        }
        else
        {
            Console.WriteLine("  open   -> (no sample project on disk; skipped)");
        }

        Console.WriteLine("\nOK: the UI managed layer communicated with the native engine.");
        return 0;
    }
}
