---
name: feedback-move-quickly-be-precise
description: "User wants fast, precise fixes — don't run full regression on every small change; verify against reality, not the model; stop re-guessing"
metadata: 
  node_type: memory
  type: feedback
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

The user values speed and precision over ceremony: *"try fixing the bugs, don't spend time doing regression test every change. Only when it's a major change we'll test. We have to make things quicker and be precise."*

**Why:** during a long WPF pane-visibility bug, repeated wrong theories and re-running the same self-tests (that always passed) wasted many rounds and tokens. The user called this out directly ("i cant believe you can not fix one issue for an hour").

**How to apply:**
- Don't reflexively agree or re-litigate; when a theory is unproven, get GROUND TRUTH before shipping a fix. For UI, that meant instrumenting the real gesture to a file and reading it — which located the bug immediately after rounds of guessing.
- Verify against reality (rendered pixels, real-path logs), not the object model. See [[project-teststudio-ui]].
- Run the full 117-test suite only on meaningful changes, not every micro-edit; keep the loop tight.
- When repeatedly stuck, change the KIND of evidence rather than re-running the same failing approach.
