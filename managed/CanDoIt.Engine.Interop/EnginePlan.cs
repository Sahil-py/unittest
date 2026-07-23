using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;

namespace CanDoIt.Engine.Interop
{
    /// <summary>How a parameter should be exercised (M8 ParamRole).</summary>
    public enum ParamRole { Scalar, Pointer, Enum, Boolean, Struct, FunctionPtr, Unknown }

    /// <summary>A value worth trying for a parameter, and WHY the engine recommends it.</summary>
    public sealed class RecommendedValue
    {
        public string Value { get; internal set; }
        /// <summary>The requirement category that produced it (boundary, enum-case, null-handling...).</summary>
        public string Category { get; internal set; } = "";
        /// <summary>The engine's own rationale. Never invented here.</summary>
        public string Why { get; internal set; } = "";
        public bool HasRationale => !string.IsNullOrEmpty(Why);
    }

    /// <summary>One argument of the function-under-test, as the strategy sees it.</summary>
    public sealed class EnginePlanParam
    {
        public string Name     { get; internal set; }
        public string TypeText { get; internal set; }
        public ParamRole Role  { get; internal set; }
        public IReadOnlyList<RecommendedValue> Values { get; internal set; } = new List<RecommendedValue>();
        public override string ToString() => (TypeText + " " + Name).Trim();
    }

    /// <summary>One test requirement: what to test, and why it exists.</summary>
    public sealed class EnginePlanRequirement
    {
        public string Category    { get; internal set; }
        public string Description { get; internal set; }
        public string Rationale   { get; internal set; }
        public string Inputs      { get; internal set; }
        public string Stubs       { get; internal set; }
        public string Assertion   { get; internal set; }
        public string Target      { get; internal set; }
        public IReadOnlyList<string> Values { get; internal set; } = new List<string>();
    }

    /// <summary>
    /// The Test Plan for one function: HOW to test it, before any test exists. This is the
    /// engine's understanding of the code made visible - arguments and the values worth trying
    /// (with reasons), the stubs it needs, and whether an oracle can be produced automatically.
    /// </summary>
    public sealed class EnginePlan
    {
        public string Function  { get; internal set; }
        public string File      { get; internal set; }
        public string Signature { get; internal set; }

        public string OracleClass  { get; internal set; }
        public string OracleReason { get; internal set; }

        public int Branches { get; internal set; }
        public int Loops { get; internal set; }
        public int Switches { get; internal set; }
        public int BooleanExprs { get; internal set; }
        public int ErrorPaths { get; internal set; }
        public bool HasReturn { get; internal set; }

        public IReadOnlyList<EnginePlanParam> Params { get; internal set; } = new List<EnginePlanParam>();
        public IReadOnlyList<EnginePlanRequirement> Requirements { get; internal set; } = new List<EnginePlanRequirement>();
        public IReadOnlyList<string> ExternalDeps   { get; internal set; } = new List<string>();
        public IReadOnlyList<string> GlobalInputs   { get; internal set; } = new List<string>();
        public IReadOnlyList<string> GlobalOutputs  { get; internal set; } = new List<string>();

        /// <summary>
        /// False when the engine could not determine the declaration's extent. The frontend
        /// records only a single token per declaration, so the function's own text and its true
        /// line are NOT derivable. Reported, never approximated. (See M4.1.)
        /// </summary>
        public bool SourceAvailable { get; internal set; }
        public int  SourceLine      { get; internal set; }
    }

    public sealed partial class EngineProject
    {
        /// <summary>
        /// Plan ONE function (runs the Strategy Engine; generates no code). Re-parses the unit,
        /// so call it off the UI thread.
        /// </summary>
        public EnginePlan PlanFunction(string unitPath, string cutName)
        {
            EngineStatus st = NativeMethods.cdi_project_plan_function(_handle, unitPath, cutName);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "Could not plan " + cutName + "(): " + CandoItEngine.Describe(st));
            return GetPlan(cutName);
        }

        /// <summary>The plan previously produced for a function, or null.</summary>
        public EnginePlan GetPlan(string cutName)
        {
            var n = new PlanInfoNative();
            if (NativeMethods.cdi_project_get_plan(_handle, cutName, ref n) != EngineStatus.Ok) return null;

            var reqs = new List<EnginePlanRequirement>((int)n.RequirementCount);
            for (uint i = 0; i < n.RequirementCount; i++)
            {
                var r = new PlanRequirementNative();
                if (NativeMethods.cdi_project_get_plan_requirement(_handle, cutName, i, ref r) != EngineStatus.Ok) continue;
                reqs.Add(new EnginePlanRequirement
                {
                    Category = r.Category, Description = r.Description, Rationale = r.Rationale,
                    Inputs = r.Inputs, Stubs = r.Stubs, Assertion = r.Assertion, Target = r.Target,
                });
            }

            var pars = new List<EnginePlanParam>((int)n.ParamCount);
            for (uint i = 0; i < n.ParamCount; i++)
            {
                var p = new PlanParamNative();
                if (NativeMethods.cdi_project_get_plan_param(_handle, cutName, i, ref p) != EngineStatus.Ok) continue;

                var vals = new List<RecommendedValue>((int)p.ValueCount);
                for (uint k = 0; k < p.ValueCount; k++)
                {
                    var v = new NameInfoNative();
                    if (NativeMethods.cdi_project_get_plan_param_value(_handle, cutName, i, k, ref v) != EngineStatus.Ok) continue;
                    // WHY: the requirement that produced this value for THIS parameter. The
                    // engine states the reason; we only locate it - we never write one.
                    //
                    // Match on `target` first. Do NOT rely on finding the value inside `inputs`:
                    // that field is a fixed-width ABI string and a long enum list is truncated,
                    // which silently left later enumerators with no reason at all.
                    var targeted = reqs.Where(rq => string.Equals(rq.Target, p.Name, StringComparison.Ordinal)).ToList();
                    var src = targeted.FirstOrDefault(rq => !string.IsNullOrEmpty(rq.Inputs) &&
                                                            rq.Inputs.IndexOf(v.Name, StringComparison.Ordinal) >= 0)
                           ?? targeted.FirstOrDefault();
                    vals.Add(new RecommendedValue
                    {
                        Value = v.Name,
                        Category = src?.Category ?? "",
                        Why = src?.Rationale ?? "",
                    });
                }
                pars.Add(new EnginePlanParam
                {
                    Name = p.Name, TypeText = p.TypeText, Role = ParseRole(p.Role), Values = vals,
                });
            }

            var ext = new List<string>((int)n.ExternalDepCount);
            for (uint i = 0; i < n.ExternalDepCount; i++)
            {
                var v = new NameInfoNative();
                if (NativeMethods.cdi_project_get_plan_external(_handle, cutName, i, ref v) == EngineStatus.Ok) ext.Add(v.Name);
            }
            var gin = ReadGlobals(cutName, n.GlobalInputCount, 0);
            var gout = ReadGlobals(cutName, n.GlobalOutputCount, 1);

            return new EnginePlan
            {
                Function = n.Function, File = n.File, Signature = n.Signature,
                OracleClass = n.OracleClass, OracleReason = n.OracleReason,
                Branches = (int)n.Branches, Loops = (int)n.Loops, Switches = (int)n.Switches,
                BooleanExprs = (int)n.BooleanExprs, ErrorPaths = (int)n.ErrorPaths,
                HasReturn = n.HasReturn != 0,
                Params = pars, Requirements = reqs, ExternalDeps = ext,
                GlobalInputs = gin, GlobalOutputs = gout,
                // A 1-byte slice + line 0 means the extent was never recorded. Say so.
                SourceAvailable = n.SourceBytes > 2 && n.SourceLine > 0,
                SourceLine = (int)n.SourceLine,
            };
        }

        private List<string> ReadGlobals(string cut, uint count, uint outputs)
        {
            var list = new List<string>((int)count);
            for (uint i = 0; i < count; i++)
            {
                var v = new NameInfoNative();
                if (NativeMethods.cdi_project_get_plan_global(_handle, cut, i, outputs, ref v) == EngineStatus.Ok)
                    list.Add(v.Name);
            }
            return list;
        }

        private static ParamRole ParseRole(string r)
        {
            switch ((r ?? "").ToLowerInvariant())
            {
                case "scalar":      return ParamRole.Scalar;
                case "pointer":     return ParamRole.Pointer;
                case "enum":        return ParamRole.Enum;
                case "boolean":     return ParamRole.Boolean;
                case "struct":      return ParamRole.Struct;
                case "functionptr":
                case "function-ptr":
                case "function pointer": return ParamRole.FunctionPtr;
                default: return ParamRole.Unknown;
            }
        }
    }
}
