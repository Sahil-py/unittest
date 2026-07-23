#include "testmodel/renderer.h"

#include <string>

namespace cdi::testmodel {

namespace {

// M5 Rich SmartStubs runtime (ADR-030). A SEPARATE, plain-C appendix (survives TASKING ctc) with its OWN
// table keyed by name - it does NOT extend the existing cdi_stub table (so generate_runtime_header stays
// byte-identical). Emitted by render_suite ONLY when TestProject.rich_stubs_enabled. Precedence in
// cdi_rich_eval: argument rule > return sequence > (caller falls back to cdi_set_return / 0).
std::string generate_rich_runtime() {
    return
    "/* ==== CDI rich smartstub runtime (M5) ==== */\n"
    "#ifndef CDI_RICH_H\n#define CDI_RICH_H\n"
    "typedef struct { int arg_index; long long arg_value; long long return_value; } cdi_arg_rule;\n"
    "typedef struct { const char* name; long long seq[32]; int seq_len; int seq_pos;\n"
    "  cdi_arg_rule rules[16]; int rule_len; int has_min; int has_max; long long min_calls; long long max_calls; } cdi_rich_stub;\n"
    "static cdi_rich_stub cdi_rich_tbl[256]; static unsigned cdi_rich_cnt = 0;\n"
    "static const char* cdi_order_log[128]; static unsigned cdi_order_len = 0;\n"
    "static cdi_rich_stub* cdi_rich_get(const char* n){ unsigned i;\n"
    "  for(i=0;i<cdi_rich_cnt;i++){ if(cdi_rich_tbl[i].name==n || strcmp(cdi_rich_tbl[i].name,n)==0) return &cdi_rich_tbl[i]; }\n"
    "  cdi_rich_tbl[cdi_rich_cnt].name=n; cdi_rich_tbl[cdi_rich_cnt].seq_len=0; cdi_rich_tbl[cdi_rich_cnt].seq_pos=0;\n"
    "  cdi_rich_tbl[cdi_rich_cnt].rule_len=0; cdi_rich_tbl[cdi_rich_cnt].has_min=0; cdi_rich_tbl[cdi_rich_cnt].has_max=0;\n"
    "  return &cdi_rich_tbl[cdi_rich_cnt++]; }\n"
    "static const char* cdi_exp_order[64]; static unsigned cdi_exp_order_n = 0;\n"
    "static void cdi_rich_reset(void){ cdi_rich_cnt=0; cdi_order_len=0; cdi_exp_order_n=0; }\n"
    "static void cdi_expect_order_add(const char* n){ if(cdi_exp_order_n<64) cdi_exp_order[cdi_exp_order_n++]=n; }\n"
    "static void cdi_push_return(const char* n, long long v){ cdi_rich_stub* r=cdi_rich_get(n); if(r->seq_len<32) r->seq[r->seq_len++]=v; }\n"
    "static void cdi_when_arg(const char* n, int idx, long long val, long long ret){ cdi_rich_stub* r=cdi_rich_get(n);\n"
    "  if(r->rule_len<16){ r->rules[r->rule_len].arg_index=idx; r->rules[r->rule_len].arg_value=val; r->rules[r->rule_len].return_value=ret; r->rule_len++; } }\n"
    "static void cdi_expect_calls(const char* n, int hmin, long long mn, int hmax, long long mx){ cdi_rich_stub* r=cdi_rich_get(n);\n"
    "  r->has_min=hmin; r->min_calls=mn; r->has_max=hmax; r->max_calls=mx; }\n"
    "static int cdi_rich_eval(const char* n, long long* args, int argc, long long* out){ cdi_rich_stub* r=cdi_rich_get(n); int i;\n"
    "  for(i=0;i<r->rule_len;i++){ if(r->rules[i].arg_index<argc && args[r->rules[i].arg_index]==r->rules[i].arg_value){ *out=r->rules[i].return_value; return 1; } }\n"
    "  if(r->seq_pos < r->seq_len){ *out = r->seq[r->seq_pos++]; return 1; } return 0; }\n"
    "static void cdi_order_record(const char* n){ if(cdi_order_len<128) cdi_order_log[cdi_order_len++]=n; }\n"
    "static int cdi_rich_check(const char* n, unsigned actual){ cdi_rich_stub* r=cdi_rich_get(n); int ok=1;\n"
    "  if(r->has_min && (long long)actual < r->min_calls) ok=0; if(r->has_max && (long long)actual > r->max_calls) ok=0; return ok; }\n"
    // M6: RUNTIME-driven expectation checks. When configuration is loaded from data the expectations are
    // not known at render time, so the checks iterate the runtime table instead of being unrolled inline.
    "static int cdi_check_order(void){ unsigned i; if(cdi_exp_order_n==0) return 1;\n"
    "  if(cdi_order_len < cdi_exp_order_n) return 0;\n"
    "  for(i=0;i<cdi_exp_order_n;i++){ if(strcmp(cdi_order_log[i], cdi_exp_order[i])!=0) return 0; } return 1; }\n"
    "static int cdi_check_all_bounds(void){ unsigned i;\n"
    "  for(i=0;i<cdi_rich_cnt;i++){ cdi_rich_stub* r=&cdi_rich_tbl[i];\n"
    "    if(r->has_min || r->has_max){ unsigned c = cdi_call_count(r->name);\n"
    "      if(r->has_min && (long long)c < r->min_calls) return 0;\n"
    "      if(r->has_max && (long long)c > r->max_calls) return 0; } } return 1; }\n"
    "#endif\n";
}

// M6 Data-driven configuration loader. Emitted ONLY when TestProject.data_driven_config. Plain C (survives
// ctc): reads "cdi_config.dat" from the working directory and registers the stub configuration for ONE test
// at run time. Deterministic: directives are applied in file order; a missing file is a no-op (defaults).
// Names are INTERNED into stable storage because the runtime tables store the pointer.
//   Format (one fixed-arity directive per line):
//     T <test>                                  begin a test section
//     S <stub> <value>                          single return value
//     Q <stub> <value>                          append to the return sequence
//     A <stub> <argidx> <argval> <ret>          argument rule
//     C <stub> <hasmin> <min> <hasmax> <max>    call-count bounds
//     O <stub>                                  append to the expected call order
std::string generate_loader_runtime(bool rich) {
    std::string s;
    s += "/* ==== CDI data-driven stub configuration loader (M6) ==== */\n";
    s += "#ifndef CDI_LOADER_H\n#define CDI_LOADER_H\n";
    s += "static char cdi_pool[64][128]; static unsigned cdi_pool_n = 0;\n";
    s += "static const char* cdi_intern(const char* s){ unsigned i; unsigned j;\n";
    s += "  for(i=0;i<cdi_pool_n;i++){ if(strcmp(cdi_pool[i],s)==0) return cdi_pool[i]; }\n";
    s += "  if(cdi_pool_n<64){ for(j=0;s[j] && j<127;j++) cdi_pool[cdi_pool_n][j]=s[j];\n";
    s += "    cdi_pool[cdi_pool_n][j]=0; return cdi_pool[cdi_pool_n++]; }\n";
    s += "  return cdi_pool[0]; }\n";
    s += "static char cdi_cfg_line[1024];\n";
    s += "static void cdi_load_config(const char* test){\n";
    s += "  FILE* f = fopen(\"cdi_config.dat\", \"r\"); int sect = 0;\n";
    s += "  char n[128]; long long a; long long b; long long c; long long d;\n";
    s += "  if(!f) return;\n";
    s += "  while(fgets(cdi_cfg_line, (int)sizeof(cdi_cfg_line), f)){\n";
    s += "    char k = cdi_cfg_line[0];\n";
    s += "    if(k=='T'){ if(sscanf(cdi_cfg_line+1, \"%127s\", n)==1) sect = (strcmp(n,test)==0); continue; }\n";
    s += "    if(!sect) continue;\n";
    s += "    if(k=='S'){ if(sscanf(cdi_cfg_line+1, \"%127s %lld\", n, &a)==2) cdi_set_return(cdi_intern(n), a); }\n";
    if (rich) {
        s += "    else if(k=='Q'){ if(sscanf(cdi_cfg_line+1, \"%127s %lld\", n, &a)==2) cdi_push_return(cdi_intern(n), a); }\n";
        s += "    else if(k=='A'){ if(sscanf(cdi_cfg_line+1, \"%127s %lld %lld %lld\", n, &a, &b, &c)==4) cdi_when_arg(cdi_intern(n), (int)a, b, c); }\n";
        s += "    else if(k=='C'){ if(sscanf(cdi_cfg_line+1, \"%127s %lld %lld %lld %lld\", n, &a, &b, &c, &d)==5) cdi_expect_calls(cdi_intern(n), (int)a, b, (int)c, d); }\n";
        s += "    else if(k=='O'){ if(sscanf(cdi_cfg_line+1, \"%127s\", n)==1) cdi_expect_order_add(cdi_intern(n)); }\n";
    }
    s += "  }\n  fclose(f);\n}\n";
    s += "#endif\n";
    return s;
}

// Render one stub definition from its signature (records calls/args, honours configured return).
// `rich` (M5, ADR-030) is STRICTLY ADDITIVE: when false the body is byte-identical to pre-M5; when true
// the body ALSO logs call order and consults the rich runtime (sequences / argument rules) BEFORE the
// existing single-value fallback.
std::string render_stub(const StubSig& s, bool rich) {
    std::string params;
    if (s.params.empty()) params = "void";
    else for (std::size_t i = 0; i < s.params.size(); ++i) {
        if (i) params += ", ";
        params += s.params[i].type_text + " cdi_p" + std::to_string(i);
    }
    std::string body;
    body += s.return_type_text + " " + s.name + "(" + params + ") {\n";
    body += "    cdi_stub* cdi_s = cdi_stub_get(\"" + s.name + "\");\n";
    body += "    cdi_s->call_count++;\n";
    for (std::size_t i = 0; i < s.params.size(); ++i)
        body += "    cdi_record_arg(cdi_s, " + std::to_string(i) + ", (long long)cdi_p" + std::to_string(i) + ");\n";
    if (rich) body += "    cdi_order_record(\"" + s.name + "\");\n";
    if (s.returns_void) body += "    (void)cdi_s;\n";
    else if (s.returns_scalar) {
        if (rich) {
            const std::size_t n = s.params.size() < 8 ? s.params.size() : 8;
            body += "    { long long cdi_args[8]; long long cdi_rv;\n";
            for (std::size_t i = 0; i < n; ++i)
                body += "      cdi_args[" + std::to_string(i) + "] = (long long)cdi_p" + std::to_string(i) + ";\n";
            body += "      if (cdi_rich_eval(\"" + s.name + "\", cdi_args, " + std::to_string(n) +
                    ", &cdi_rv)) return (" + s.return_type_text + ")cdi_rv; }\n";
        }
        body += "    if (cdi_s->ret_configured) return (" + s.return_type_text + ")cdi_s->ret_value;\n";
        body += "    return 0;\n";
    } else {
        body += "    static " + s.return_type_text + " cdi_ret; return cdi_ret;\n";
    }
    body += "}\n";
    return body;
}

// One test function from a TestCase, given its CUT signature.
// `rich` (M5, ADR-030) is STRICTLY ADDITIVE: when false the function is byte-identical to pre-M5; when true
// it ALSO resets the rich table, registers per-stub rich rules, and checks rich expectations.
std::string render_test(const TestCase& tc, const CutInfo& cut, bool coverage, bool rich, bool data_driven) {
    std::string s;
    s += "static int " + tc.name + "(void) {\n";
    s += "    cdi_reset();\n";
    if (rich) s += "    cdi_rich_reset();\n";
    // M6: load this test's stub configuration from DATA at run time (instead of compiling it in).
    if (data_driven) s += "    cdi_load_config(\"" + tc.name + "\");\n";
    if (coverage) s += "    cdi_cov_reset();\n";

    // Globals referenced by the CUT's outputs are reset by name where the test lists them; here
    // we reset globals the case names in inputs (Kind::Global) and any oracle expectations.
    // `target` may be a member path ("ctx.state"), which needs no declaration - it is assigned
    // in place. NULL/valid are spelled the same way as for parameters below; a literal
    // `(T)(valid)` would not compile.
    for (const auto& in : tc.inputs)
        if (in.kind == InputValue::Kind::Global) {
            std::string expr;
            if (in.value == "NULL")       expr = "(" + in.type_text + ")0";
            else if (in.value == "valid") expr = "(" + in.type_text + ")cdi_valid_buf";
            else                          expr = "(" + in.type_text + ")(" + in.value + ")";
            s += "    " + in.target + " = " + expr + ";\n";
        }

    // Stub configuration. M6: when data-driven, it is LOADED at run time (cdi_load_config above) instead of
    // being compiled in here - so changing configuration needs no regeneration/recompilation/relink.
    if (!data_driven)
        for (const auto& st : tc.stubs)
            if (st.configure_return)
                s += "    cdi_set_return(\"" + st.name + "\", " + std::to_string(st.return_value) + ");\n";

    // M5 Rich SmartStubs: register per-stub rich rules (sequences / argument rules / call bounds). Emitted
    // ONLY when rich stubs are enabled - a config with no rich fields adds nothing (byte-identical).
    if (rich && !data_driven)
        for (const auto& st : tc.stubs) {
            for (long long v : st.return_sequence)
                s += "    cdi_push_return(\"" + st.name + "\", " + std::to_string(v) + "LL);\n";
            for (const auto& r : st.arg_rules)
                s += "    cdi_when_arg(\"" + st.name + "\", " + std::to_string(r.arg_index) + ", " +
                     std::to_string(r.arg_value) + "LL, " + std::to_string(r.return_value) + "LL);\n";
            if (st.has_min_calls || st.has_max_calls)
                s += "    cdi_expect_calls(\"" + st.name + "\", " + (st.has_min_calls ? "1" : "0") + ", " +
                     std::to_string(st.min_calls) + "LL, " + (st.has_max_calls ? "1" : "0") + ", " +
                     std::to_string(st.max_calls) + "LL);\n";
        }

    // Parameters: each local is declared through the ONE declarator printer (p.decl, from
    // format_decl), so the name sits INSIDE the type - the only form that is valid C for a
    // function-pointer or array parameter. The value INITIALISES the local (never a post-hoc
    // assignment), which is why a const-qualified parameter's local copy is legal here. Casts use
    // the abstract declarator (p.type_text), correct for the same tricky types.
    // FB1: fixture bindings (empty unless fixture generation was enabled at build time). A bound
    // parameter is CONSTRUCTED by its fixture instead of zero-initialised, and destroyed after the
    // call. Unbound parameters keep the existing behaviour exactly (regression-safe).
    auto find_fixture = [&](const std::string& name) -> const environment::FixtureBinding* {
        for (const auto& b : cut.fixture.bindings) if (b.param_symbol == name) return &b;
        return nullptr;
    };
    std::vector<std::string> teardowns;

    std::string args;
    for (std::size_t i = 0; i < cut.params.size(); ++i) {
        const auto& p = cut.params[i];
        std::string local = "cdi_p" + std::to_string(i);
        if (const environment::FixtureBinding* fb = find_fixture(p.name)) {
            if (!fb->extra_decl.empty()) s += "    " + fb->extra_decl + "\n";
            if (!fb->setup_stmt.empty()) s += "    " + fb->setup_stmt + "\n";
            s += "    " + p.decl + " = " + fb->bind_expr + ";\n";       // construct the object
            if (!fb->teardown_call.empty()) teardowns.push_back(fb->teardown_call + "(" + local + ");");
        } else {
            // WI-08 SPIKE: does this case drive any MEMBER of this parameter (target "st->field")?
            // If so the parameter must point at real storage, so materialise an object of the
            // pointee type, assign the named members, and aim the pointer at it. This is what makes
            // a boundary that lives on a struct member - `st->accumulator + arg` overflowing -
            // reachable at all; driving the pointer alone can only ever produce NULL-or-zeroed.
            const std::string prefix = p.name + "->";
            std::vector<const InputValue*> members;
            for (const auto& in : tc.inputs) {
                if (in.kind != InputValue::Kind::Parameter) continue;
                if (in.target.rfind(prefix, 0) == 0 && in.target.size() > prefix.size())
                    members.push_back(&in);
            }

            if (!members.empty() && !p.pointee_type_text.empty()) {
                const std::string obj = local + "_obj";
                s += "    " + p.pointee_type_text + " " + obj + " = {0};\n";
                for (const InputValue* in : members) {
                    const std::string field = in->target.substr(prefix.size());
                    s += "    " + obj + "." + field + " = (" + in->value + ");\n";
                }
                s += "    " + p.decl + " = &" + obj + ";\n";
            } else {
                std::string init = "{0}";   // default: zero-initialise
                for (const auto& in : tc.inputs) {   // a parameter input targeting this name overrides it
                    if (in.kind != InputValue::Kind::Parameter || in.target != p.name) continue;
                    if (in.value == "NULL")       init = "(" + p.type_text + ")0";
                    else if (in.value == "valid") init = "(" + p.type_text + ")cdi_valid_buf";
                    else                          init = "(" + p.type_text + ")(" + in.value + ")";
                }
                s += "    " + p.decl + " = " + init + ";\n";
            }
        }
        if (!args.empty()) args += ", ";
        args += local;
    }

    // Invoke (crash-guarded).
    if (cut.returns_void) {
        s += "#if defined(_MSC_VER)\n    __try {\n#endif\n";
        s += "        " + cut.name + "(" + args + ");\n";
        s += "#if defined(_MSC_VER)\n    } __except(1) { cdi_assert(0, \"" + tc.name + " CRASHED\"); }\n#endif\n";
        s += "    printf(\"CDI_TEST " + tc.name + " ret=void\\n\");\n";
    } else {
        s += "    " + cut.return_type_text + " cdi_r = {0};\n";
        s += "#if defined(_MSC_VER)\n    __try {\n#endif\n";
        s += "        cdi_r = " + cut.name + "(" + args + ");\n";
        s += "#if defined(_MSC_VER)\n    } __except(1) { cdi_assert(0, \"" + tc.name + " CRASHED\"); }\n#endif\n";
        if (cut.returns_scalar)
            s += "    printf(\"CDI_TEST " + tc.name + " ret=%lld\\n\", (long long)cdi_r);\n";
        else
            s += "    (void)cdi_r; printf(\"CDI_TEST " + tc.name + " ret=aggregate\\n\");\n";
    }

    // FB1: destroy fixture objects (reverse construction order) after the CUT has run.
    for (auto it = teardowns.rbegin(); it != teardowns.rend(); ++it)
        s += "    " + *it + "\n";

    // Oracle RECORDS: machine-readable actuals for golden capture + regression diff.
    for (const auto& st : tc.stubs)
        s += "    printf(\"CDI_REC " + tc.name + " stub " + st.name + "=%u\\n\", cdi_call_count(\"" + st.name + "\"));\n";
    for (const auto& g : cut.output_globals)
        s += "    printf(\"CDI_REC " + tc.name + " global " + g.name + "=%lld\\n\", (long long)" + g.name + ");\n";

    // Oracle ASSERTIONS: only when expected values are populated (record mode leaves them empty
    // -> a smoke assertion; verify mode compares actual vs expected).
    bool asserted = false;
    if (tc.oracle.has_expected_return && cut.returns_scalar) {
        s += "    cdi_assert((long long)cdi_r == " + std::to_string(tc.oracle.expected_return) +
             "LL, \"" + tc.name + " return\");\n";
        asserted = true;
    }
    for (const auto& st : tc.stubs)
        if (st.expect_called) {
            s += "    cdi_assert(cdi_call_count(\"" + st.name + "\") == " +
                 std::to_string(st.expected_call_count) + "u, \"" + tc.name + " stub " + st.name + " calls\");\n";
            asserted = true;
        }
    for (const auto& [n, v] : tc.oracle.expected_globals) {
        s += "    cdi_assert((long long)" + n + " == " + std::to_string(v) + "LL, \"" +
             tc.name + " global " + n + "\");\n";
        asserted = true;
    }

    // A USER-AUTHORED assertion (WI-03). This was a DEAD FIELD: `user_expression` was stored,
    // serialized, folded into the build signature and scored by SelectionEngine - and never
    // rendered. An engineer could write the one assertion they actually cared about, watch it force
    // a rebuild and change test selection, and get a harness that silently did not check it.
    //
    // Emitted VERBATIM. It is the engineer's expression over the CUT's own locals (`cdi_r`, the
    // parameters), and rewriting it would be guessing at their intent; if it does not compile, the
    // build fails loudly with their text in the error, which is the correct feedback.
    if (!tc.oracle.user_expression.empty()) {
        s += "    cdi_assert(" + tc.oracle.user_expression + ", \"" + tc.name + " user assertion\");\n";
        asserted = true;
    }

    if (!asserted)
        s += "    cdi_assert(1, \"" + tc.name + " executed\");\n";

    // M5 Rich SmartStubs expectations: call-count bounds (min/max) and cross-stub call order. Additive:
    // emitted only when rich stubs are enabled and the config carries the expectation.
    if (rich && data_driven) {
        // M6: expectations are DATA, so they are not known at render time - check the runtime tables.
        // Both checks are no-ops when nothing is configured, so this is safe for every test.
        s += "    cdi_assert(cdi_check_all_bounds(), \"" + tc.name + " stub call bounds\");\n";
        s += "    cdi_assert(cdi_check_order(), \"" + tc.name + " call order\");\n";
    } else if (rich) {
        for (const auto& st : tc.stubs)
            if (st.has_min_calls || st.has_max_calls)
                s += "    cdi_assert(cdi_rich_check(\"" + st.name + "\", cdi_call_count(\"" + st.name +
                     "\")), \"" + tc.name + " stub " + st.name + " call bounds\");\n";
        if (!tc.expected_call_order.empty()) {
            const std::string k = std::to_string(tc.expected_call_order.size());
            s += "    { const char* cdi_exp[] = {";
            for (const auto& n : tc.expected_call_order) s += "\"" + n + "\", ";
            s += "}; int cdi_ok = (cdi_order_len >= " + k + "u); unsigned cdi_i;\n";
            s += "      for (cdi_i = 0; cdi_i < " + k + "u && cdi_ok; ++cdi_i)\n";
            s += "          if (strcmp(cdi_order_log[cdi_i], cdi_exp[cdi_i]) != 0) cdi_ok = 0;\n";
            s += "      cdi_assert(cdi_ok, \"" + tc.name + " call order\"); }\n";
        }
    }

    if (coverage) s += "    cdi_cov_report(\"" + tc.name + "\");\n";
    s += "    return cdi_assert_failures;\n}\n";
    return s;
}

}  // namespace

std::string render_suite(const TestProject& p, const std::string& compat, const std::string& runtime) {
    const bool rich = p.rich_stubs_enabled;         // M5: opt-in gate. false => byte-identical to pre-M5.
    const bool data_driven = p.data_driven_config;   // M6: opt-in gate. false => byte-identical to pre-M6.
    std::string src;
    src += compat + "\n";
    src += runtime + "\n";
    if (rich) src += generate_rich_runtime() + "\n";
    if (data_driven) src += generate_loader_runtime(rich) + "\n";
    src += "static char cdi_valid_buf[256];  /* non-NULL 'valid pointer' target */\n\n";

    // Embedded CUT source(s).
    for (const auto& cut : p.cuts)
        if (!cut.source.empty()) src += "/* ==== function under test ==== */\n" + cut.source + "\n\n";

    // Stubs + external-global storage.
    src += "/* ==== generated stubs ==== */\n";
    for (const auto& s : p.stub_sigs) src += render_stub(s, rich) + "\n";
    // type_text is the COMPLETE declarator (name included) from format_decl - see builder (B4a).
    for (const auto& g : p.extern_globals) src += g.type_text + ";\n";
    src += "\n";

    // FB1: fixture-provided runtime (e.g. a real heap allocator so heap-allocating constructors
    // return valid objects instead of the stubbed NULL). Emitted once; empty unless a fixture needs it.
    std::string fx_rt;
    for (const auto& cut : p.cuts)
        if (!cut.fixture.runtime.empty() && fx_rt.find(cut.fixture.runtime) == std::string::npos)
            fx_rt += cut.fixture.runtime;
    if (!fx_rt.empty()) src += "/* ==== fixture runtime ==== */\n" + fx_rt + "\n";

    // Traceability manifest.
    src += "/* ==== CDI TEST MANIFEST (traceability) ====\n";
    for (const auto& c : p.cases) {
        src += "   test " + std::to_string(c.id) + " '" + c.name + "' category=" + c.category +
               " oracle=" + std::string(to_string(c.oracle.classification));
        for (const auto& r : c.requirement_links) src += " <= " + r;
        src += "\n";
    }
    src += "==== end manifest ==== */\n\n";

    // Test functions.
    for (const auto& c : p.cases) {
        const CutInfo* cut = p.find_cut(c.cut);
        if (!cut) continue;
        src += render_test(c, *cut, p.coverage_enabled, rich, data_driven) + "\n";
    }

    // Runner. Additive process-per-test support (E2 crash isolation): with a numeric argv[1] = N,
    // run ONLY test index N (0-based) and still emit the normal summary; with no argument, run
    // every test exactly as before. The Execution layer spawns one process per test so a crashing
    // test cannot terminate the remaining tests. No-argument behaviour is byte-for-byte unchanged
    // for the other backends.
    src += "int main(int argc, char** argv) {\n";
    // UNBUFFERED stdout, so a crash cannot swallow the evidence.
    //
    // A CUT called with generated inputs can fault, and when stdout is block-buffered to a file
    // the process dies with its buffer unwritten - the run log comes back EMPTY. Observed on
    // FreeRTOS vQueueDelete: the harness compiled, linked and ran, yet produced no output at all,
    // so there was nothing to say which test crashed or what passed before it. Unbuffered output
    // costs a little speed and turns a silent crash into a located one.
    src += "    setvbuf(stdout, (char*)0, _IONBF, 0);\n";
    src += "    int total = 0, passed = 0;\n";
    src += "    int cdi_only = -1;\n";
    src += "    if (argc > 1) { cdi_only = 0; const char* cdi_s = argv[1];\n";
    src += "        while (*cdi_s >= '0' && *cdi_s <= '9') { cdi_only = cdi_only * 10 + (*cdi_s - '0'); ++cdi_s; } }\n";
    src += "    int cdi_idx = 0;\n";
    for (const auto& c : p.cases) {
        const CutInfo* cut = p.find_cut(c.cut);
        if (!cut) continue;

        // WI-17: a DISABLED test is not executed, but it is announced. It is deliberately excluded
        // from `total` (it was not run, so counting it as a pass would be a lie) while still
        // emitting a CDI_RESULT line, so every consumer sees that a check exists and was skipped.
        //
        // Dropping it entirely would let someone disable a failing test and get a green suite over
        // a smaller total, with nothing anywhere recording that a check was switched off - which for
        // a certification tool is indistinguishable from evidence of correctness.
        //
        // The index still advances, so `--only N` keeps addressing the same test whether or not its
        // neighbours are enabled.
        if (!c.enabled) {
            src += "    printf(\"CDI_RESULT " + c.name + " SKIPPED\\n\"); ++cdi_idx;\n";
            continue;
        }

        src += "    if (cdi_only < 0 || cdi_only == cdi_idx) { total++; { int f = " + c.name + "();"
               " if (f == 0) passed++; printf(\"CDI_RESULT " + c.name + " %s\\n\", f == 0 ? \"PASS\" : \"FAIL\"); } }"
               " ++cdi_idx;\n";
    }
    src += "    printf(\"CDI_TESTS total=%d passed=%d\\n\", total, passed);\n";
    src += "    return total == passed ? 0 : 1;\n}\n";
    return src;
}

// M6: render the RUNTIME stub-configuration data (the file the data-driven harness loads). This is pure
// DATA - it contains no generated code, and rewriting it changes behaviour with NO rebuild. Deterministic:
// emitted in model order. See generate_loader_runtime() for the (fixed-arity, one-per-line) grammar.
std::string render_stub_data(const TestProject& p) {
    std::string d;
    for (const TestCase& c : p.cases) {
        d += "T " + c.name + "\n";
        for (const StubConfig& st : c.stubs) {
            if (st.configure_return) d += "S " + st.name + " " + std::to_string(st.return_value) + "\n";
            for (long long v : st.return_sequence) d += "Q " + st.name + " " + std::to_string(v) + "\n";
            for (const auto& r : st.arg_rules)
                d += "A " + st.name + " " + std::to_string(r.arg_index) + " " +
                     std::to_string(r.arg_value) + " " + std::to_string(r.return_value) + "\n";
            if (st.has_min_calls || st.has_max_calls)
                d += "C " + st.name + " " + (st.has_min_calls ? "1" : "0") + " " + std::to_string(st.min_calls) +
                     " " + (st.has_max_calls ? "1" : "0") + " " + std::to_string(st.max_calls) + "\n";
        }
        for (const std::string& n : c.expected_call_order) d += "O " + n + "\n";
    }
    return d;
}

}  // namespace cdi::testmodel
