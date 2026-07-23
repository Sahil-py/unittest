# EM1 — Environment Model (Infrastructure)

**Phase 3, milestone 1.** Introduces the Environment Model as a first-class, serializable subsystem.
**Infrastructure only:** no fixture synthesis, no inference, no change to any generated test or
execution result. It establishes the abstractions and their persistence before any intelligence is
added.

---

## Files changed

**New module — `native/Environment/`:**
- `include/environment/environment_model.h` — the domain types (`ObjectInstance`, `Property`,
  `Relationship`, `EnvAction`/`SetupAction`/`TeardownAction`, `ScenarioStep`, `Scenario`, `Fixture`)
  and the `EnvironmentModel` aggregate + `serialize`/`deserialize`.
- `include/environment/object_factory.h` — `IObjectFactory` (interface only; the domain seam).
- `include/environment/environment_repository.h` — `IEnvironmentRepository` + a minimal
  `InMemoryEnvironmentRepository`.
- `src/environment_model.cpp` — model methods + equality.
- `src/serialization.cpp` — the versioned wire format.
- `Environment.vcxproj` — static library (leaf; standard library only).

**Wiring (one insertion point):**
- `TestModel/include/testmodel/test_case.h` — `TestProject` gains `environment::EnvironmentModel
  environment;` (empty by default).
- `TestModel/src/serialization.cpp` — embeds the environment **only when non-empty** (byte-identical
  output otherwise); reads it back if present.
- `TestModel/TestModel.vcxproj` — references Environment.

**Build + test:**
- `Directory.Build.props` — adds `Environment\include` to the public include set.
- `NativeTests/src/test_em_environment.cpp` (new) + `main.cpp` (registration) +
  `NativeTests.vcxproj` (file + reference).

No changes to Frontend, Parser, Semantic, Analysis, Strategy, Generation, Execution, Coverage, or UI.

---

## Architecture

```
        ┌──────────────────────── Environment (new leaf module) ────────────────────────┐
        │  EnvironmentModel  ── objects, relationships, setup/teardown, scenarios,       │
        │                       fixtures  (+ add_object / enumerate / find / equality)   │
        │  IObjectFactory    ── domain seam: "type_name" -> objects + setup actions      │
        │                       (interface only; no concrete factory in EM1)             │
        │  IEnvironmentRepository / InMemoryEnvironmentRepository ── persistence seam     │
        │  serialize / deserialize ── self-contained, versioned (kSchemaVersion = 1)     │
        └───────────────────────────────────────────────────────────────────────────────┘
```

The core is domain-agnostic: an `ObjectInstance` carries a C `type_name` and opaque `Property`
values; a `SetupAction` carries an opaque `expression`. No FreeRTOS/AUTOSAR/POSIX/bare-metal
knowledge is encoded — that enters later, each toolchain as its own `IObjectFactory`.

**Integration point (inserted exactly once, inert):**

```
Analysis → Strategy → Generation → Execution
                          │
                          ▼  the project a CUT is generated into carries its environment
                    TestProject.environment  (EnvironmentModel, empty in EM1)
```

The Environment Model enters at the **Generation/TestModel boundary**: a `TestProject` — the
persisted document Generation produces and Execution consumes — now *carries* an `EnvironmentModel`.
In EM1 it is always empty; generation does not read it and the renderer does not emit it, so every
harness and every execution result is unchanged. This is the single seam a later milestone will use
to construct valid inputs.

---

## Ownership

| Concern | Owner |
|---|---|
| Environment domain model, serialization, factory/repository interfaces | **Environment** (new) |
| Carrying the environment with a test project (persistence wiring) | **TestModel** (`TestProject`) |
| Future: constructing valid objects for a toolchain | **Environment** (`IObjectFactory` impls) |
| Future: consuming the environment to emit valid inputs | **Generation** (later milestone) |

`Environment` is a leaf module (depends on nothing) so it can be reasoned about, persisted, and
diffed independently — the same discipline as the canonical TestCase model. `TestModel` depends on
`Environment` (never the reverse), which is why the two serializers are kept separate (the project
embeds the environment's own versioned text rather than sharing `testmodel::json`).

---

## Why this belongs in a new module

The measured Root-Cause Analysis showed 154/186 failures are one missing capability: a runtime
environment (valid objects + initialised state). That capability is orthogonal to parsing, analysis,
generation, and execution, and must be reusable across toolchains (FreeRTOS, AUTOSAR, bare-metal,
POSIX). Folding it into an existing module would couple domain-agnostic environment data to a
specific stage; a dedicated leaf module keeps it a first-class, independently-versioned subsystem —
which is precisely the goal of this milestone.

---

## Validation

`run_em1_tests()` (in `test_em_environment.cpp`) demonstrates, and the full native suite gates
regression:

- **Required flow:** create `EnvironmentModel` → add a `QueueHandle_t` object → `serialize` →
  `deserialize` → **equality holds**; enumerate/find/count/empty behave.
- **Full-shape round-trip:** a model populating every collection (with values containing tabs and
  newlines) round-trips exactly, and re-serialization is byte-identical (deterministic).
- **Malformed input** fails `deserialize` and leaves the model empty (bad header / wrong version).
- **Repository** save/load reconstructs an equal model through real serialization.
- **Inert wiring:** a `TestProject` with an empty environment serializes with **no** `environment`
  key (byte-identical to before EM1); a project carrying an environment persists and reloads it.
- **Regression:** native suite green; no generated test changed; execution distribution unchanged
  (EM1 touches nothing execution reads).

---

## Future extension points

- **`IObjectFactory` implementations** — the domain seam. A `FreeRtosObjectFactory` will map
  `QueueHandle_t → xQueueCreate(...)`, emit the `ObjectInstance` + `SetupAction`/`TeardownAction`,
  and (a later milestone) be selected per profile. AUTOSAR/POSIX/bare-metal are peers.
- **Generation consumes the environment** — the builder/renderer will read
  `TestProject.environment` to declare objects, run setup before the CUT call, pass valid handles,
  and run teardown after. (Not in EM1.)
- **Scenarios** — named environment variants ("empty queue" vs "full queue") drive multiple tests
  from one fixture.
- **Fixtures + repository** — reusable, shareable environments persisted per project or library.
- **Inference (future, explicitly out of EM1)** — deriving a required environment from the CUT's
  precondition asserts / parameter types.

**EM1 is complete: the Environment Model exists as a first-class subsystem, is serializable and
versioned, and is wired into the pipeline without changing any behaviour. Stop.**
