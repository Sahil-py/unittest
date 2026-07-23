// profile/compiler_invocation.h - ICompilerInvocation + IValidationBackend.
//
// PURPOSE
//   Abstract "run a real compiler and tell me what layout it chose" so that validation
//   works against tricore-elf-gcc today and TASKING ctc later WITHOUT changing any layout
//   code. Compiler validation is an implementation concern, not an architectural blocker.
//
// RESPONSIBILITY
//   ICompilerInvocation : turn an abstract type into a probe, compile it, hand back the
//                         compiler-decided layout (read from DWARF).
//   IValidationBackend  : a named source of ground truth (a specific compiler + version).
//
// DEPENDENCIES  Core, profile/type_desc, profile/layout_result. (No process/DWARF details
//   leak into the interface - those live in the concrete backend, in the M2C tooling.)
//
// THREAD SAFETY
//   A backend may spawn a subprocess per call; each call is independent and self-contained
//   (its own temp files). Implementations must document their own concurrency; the
//   interface imposes none.
//
// COMPLEXITY  Dominated by an external process. Not on any hot path - it runs in CI.
//
// WHY AN INTERFACE (the design point the mandate asks for)
//   "Design the validation backend so TASKING ctc.exe can be added later without changing
//   implementation." A GccDwarfBackend and a future TaskingDwarfBackend both implement
//   this; the conformance suite depends only on the interface. Swapping the reference
//   compiler is a registration change, not a rewrite.

#pragma once

#include "core/expected.h"
#include "profile/confidence.h"
#include "profile/layout_result.h"
#include "profile/type_desc.h"

#include <string>
#include <string_view>

namespace cdi::profile {

// What a real compiler reported for a type, extracted from its DWARF.
struct ObservedLayout {
    LayoutResult layout;               // size/align/offsets the COMPILER chose
    std::string  compiler_id;          // e.g. "tricore-elf-gcc-11.3.1"
    Confidence   confidence = Confidence::Verified;  // it came from a compiler -> verified
};

// A backend that can extract ground-truth layout from a specific compiler.
class IValidationBackend {
public:
    virtual ~IValidationBackend() = default;

    // Identity of the reference compiler (for the confidence trail).
    [[nodiscard]] virtual std::string_view id() const noexcept = 0;

    // Is this backend actually usable in THIS environment? (Compiler installed and
    // runnable.) A backend that cannot run must say so - and the suite skips it loudly
    // rather than reporting a false pass.
    [[nodiscard]] virtual bool available() const noexcept = 0;

    // Compile a probe for `type` and return the layout the compiler decided.
    //
    // Errors: NotFound (compiler missing), IoError (compile/DWARF-read failed),
    //         Unsupported (the type cannot be expressed as a probe).
    [[nodiscard]] virtual core::Result<ObservedLayout> observe(const TypeDesc& type) = 0;
};

// The C-source probe an invocation compiles. Emitting this is the reusable half of the
// backend; the concrete backend adds "compile it and read the DWARF".
struct Probe {
    std::string source;       // a self-contained .c file declaring the probe type/object
    std::string root_symbol;  // the object whose type DWARF we will read
};

// Turns an abstract TypeDesc into a compilable probe. Compiler-agnostic - the SOURCE is
// standard C; the compiler-specific spelling of attributes (if any) is the profile's job,
// not this generator's.
class IProbeGenerator {
public:
    virtual ~IProbeGenerator() = default;
    [[nodiscard]] virtual core::Result<Probe> generate(const TypeDesc& type) = 0;
};

}  // namespace cdi::profile
