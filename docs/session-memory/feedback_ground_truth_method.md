---
name: feedback_ground_truth_method
description: "Manual ground truth written BEFORE running the engine is the only instrument that catches CanDoIt's characteristic silent-absence defects"
metadata: 
  node_type: memory
  type: feedback
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

CanDoIt's characteristic defect is **producing less than it should, silently**: a requirement never
generated, a function never marked static, a function never reached, a configuration never chosen.
Every one is an *absence*. The test suite asserts what is present and almost nothing asserts what is
missing, so it stays green through all of them.

The instrument that works: write a manual ground truth by **reading the source**, freeze it, then
compare. Four defects found this way (WI-37 cast boundaries, is_static never computed,
address-taken functions classified dead, WI-38 inferred include path) — none catchable by the
existing suite.

**Why:** a ground truth derived from the tool under test cannot falsify the tool under test. Order
matters as much as independence — once the engine's answer is visible it is very hard not to
rationalise the manual count toward it.

**How to apply:** freeze the ground truth in a doc before running anything; record mismatches as
MATCH/MISS/EXTRA/WRONG before diagnosing; expect the manual analysis to be wrong sometimes and
record those corrections too (2 of 7 checks here were manual errors). Distinguish *convention
difference* from *defect* before logging a finding. See docs/validation/groundtruth/ and
[[project_roadmap_v1]], [[feedback_move_quickly_be_precise]].
