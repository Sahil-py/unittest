---
name: project-teststudio-ui
description: "CanDoIt Test Studio WPF app (managed/TestStudio) — architecture, and hard-won WPF/AvalonDock UI lessons captured in UI-Development-Notes.md"
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

CanDoIt Test Studio: commercial WPF desktop app for embedded-C unit testing (VectorCAST/Tessy/LDRA competitor), built on the frozen C++ native engine. Located at `candoit_clone_remote/candoit/managed/TestStudio`.

**Architecture (approved, frozen):** layer seams enforced by TFM — `Core`/`Services`/`ViewModels` target `net8.0` (WPF unreachable, so logic is unit-testable), app targets `net8.0-windows`. Uses AvalonDock (Dirkster) + CommunityToolkit.Mvvm + Microsoft.Extensions.Hosting. UX contract: "Stable Frame, Fluid Documents"; `IDocumentManager` owns policy, `DockingHost`/`PaneVisibilityController` own translation. Runs from `src/CanDoIt.TestStudio/CanDoIt.TestStudio.csproj`; profile at `%APPDATA%\CanDoIt\TestStudio\` (layout.xml, settings.json, diag.log).

**UI lessons doc:** `managed/TestStudio/docs/UI-Development-Notes.md` — read before touching menus, docking, or pane show/hide. Distilled from real defects across several debugging sessions. Key rules:
- The model is not the screen — verify rendered pixels (VisualTreeHelper) or the real-gesture file log, never model-only assertions. "Works when called from code" ≠ UI works.
- WPF menus: dispatch via ONE bubbling `MenuItem.Click` handler on the `<Menu>`, NOT per-item `Command` bound through an implicit style in `Menu.Resources` (that style doesn't reach submenu-popup items → every entry silently inert). This was the multi-session "can't re-add pane" bug.
- Never replace a ControlTemplate that carries behaviour (broke docking + menus twice); restyle via setters.
- Unhandled XamlParseException during template instantiation fails silently — wire DispatcherUnhandledException logging.
- AvalonDock show/hide: recreate a fresh LayoutAnchorable at factory edge rather than restore (Show() needs runtime-only container memory that isn't persisted; empty containers become 0px traps). Handle IsAutoHidden.
- Testing UI: assured = WPF-free logic unit tests + in-app self-tests + always-on file diagnostics of the real path. Unreliable = synthetic input / UI-automation invoke (foreground lock, DPI, focus all defeat it here — 200% DPI dev machine).

Relates to [[feedback-move-quickly-be-precise]].
