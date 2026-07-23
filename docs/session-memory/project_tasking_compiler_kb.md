---
name: project-tasking-compiler-kb
description: TASKING TriCore Compiler Knowledge Base for CAN Do It unit-testing platform — location and structure
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

CAN Do It is a commercial embedded-C unit testing platform (VectorCAST-style) supporting multiple compilers via a generic abstraction layer. TASKING TriCore is the first supported compiler.

The reverse-engineered Compiler Knowledge Base lives at `CompilerProfiles/Tasking/` (relative to `c:\Users\sahil\Documents\Codex`). Built from `candoit_clone_remote/taskking_compiler_doc/smartcode_ctc_user_guide_v10.2r1.pdf` (TASKING SmartCode v10.2r1, TC1.8/AURIX).

Structure: 12 JSON files (compiler_profile, executables, compiler_flags [86 ctc opts], linker_flags [52 ltc], assembler_flags [38 astc], predefined_macros, keywords, pragmas, attributes, data_types, memory_qualifiers, intrinsic_functions) + 9 MD files (Overview, language_extensions, build_process, include_search, runtime, linker, parser_notes [key file], unsupported_features, MISSING_INFORMATION) + examples/ (parser_test_cases.json + 5 category walkthroughs).

Intended consumers: Project Import, Parser, AST Builder, Stub/Driver/Skeleton Generators, Compiler Launcher, Linker, AI Assistant. Tools: cctc(control), ctc(C), cptc(C++), astc(asm), ltc(link), artc(archive). Key ABI facts: int=32-bit/16-bit-aligned, pointers always 32-bit (circ=64-bit), char signed by default. Intrinsics have no linkable def → host builds must stub them. See [[project-flash-tool-plan]] and [[project-uds-sw-update]] for other work in this workspace.
