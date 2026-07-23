# UI Development Notes — WPF / AvalonDock

Hard-won lessons from real defects in CanDoIt Test Studio. Every item here cost real
debugging time. Read before touching menus, docking, or anything that shows/hides a pane.

---

## 0. The meta-lesson: the model is not the screen

The single most expensive mistake, made repeatedly: **verifying a fix against the object
model instead of the rendered pixels.** Time and again the model said `IsVisible=True,
width=320` while the screen showed nothing — a pane at `0x0`, a menu item that was inert, a
visual tree aborted mid-build by an exception.

- A view-model / layout-model assertion proves the *logic*, not that anything reached the
  screen. WPF can silently drop a subtree (see §3) and the model never knows.
- When a UI bug is reported, **measure the real thing**: `VisualTreeHelper` for actual
  `ActualWidth`/`ActualHeight`, or the app's own file log written during a *real* gesture.
- "It works when I call the method from code" is **not** evidence the UI works. The whole
  bug usually lives between the click and the method.

---

## 1. Menu commands: use ONE bubbling handler, not per-item bindings

**Defect:** `View > Properties` (and every submenu entry) was completely inert — a click
produced neither a command nor a handler call. The app's own diagnostic log proved it: the
hide gesture logged, the click logged *nothing*.

**Cause:** the `Command` was bound through an **implicit `Style` in `Menu.Resources`**. That
style does **not** reliably reach `MenuItem`s rendered inside **submenu popups** — popups are a
separate visual tree, and implicit-style resolution into them is unreliable. Every entry under
a submenu had no command attached.

**Rule:** for a data-bound `Menu`, dispatch actions with a **single `MenuItem.Click` handler
on the `Menu` element**. `MenuItem.ClickEvent` bubbles, so one handler catches clicks from
every descendant regardless of styling or which popup hosts it. Read the clicked item's
view-model (`e.OriginalSource`) and act on it.

```xml
<Menu ItemsSource="{Binding Menu}" MenuItem.Click="OnMenuBarItemClick">
```
```csharp
private void OnMenuBarItemClick(object sender, RoutedEventArgs e)
{
    if (e.OriginalSource is not MenuItem { DataContext: MenuItemViewModel item }) return;
    if (item.Children.Count > 0 || item.IsSeparator) return;   // headers only expand
    // dispatch: pane entry -> show pane; command entry -> execute if CanExecute
}
```

Do **not** rely on `Command="{Binding ...}"` set through `Menu.Resources` for popup items. If
you keep per-item command bindings, verify with a real click that they actually fire — an
implicit style that "looks right" is exactly how this shipped broken.

---

## 2. Never replace a ControlTemplate that carries behaviour

**Defect (twice):** docking broke completely, and later the View menu's submenus could not
expand. Both from the same mistake.

**Cause:** overriding a control's `Style`/`ControlTemplate` with one that dropped the parts
carrying behaviour — the draggable tab strip in `AnchorablePaneControlStyle`, the nested
submenu `Popup` in the menu template. AvalonDock's `LayoutAnchorablePaneControl` has **no
type-keyed theme fallback**, so a template override with no `BasedOn` simply deletes the
behaviour.

**Rule:** restyle via **setters only** (colours, padding, brushes). If you must retemplate,
start from the framework's real template (extract `generic.xaml` at runtime) and keep every
behavioural part. Theme only what is safe to theme.

---

## 3. An unhandled exception during template instantiation fails SILENTLY

**Defect:** a whole pane never rendered; the model reported it present and correct.

**Cause:** a `XamlParseException` (`StaticResourceHolder`) thrown while a `DataTemplate` was
instantiated. WPF aborted that part of the visual tree; surfaces after the failure never
appeared. Nothing surfaced the exception.

**Rules:**
- Always wire `Application.DispatcherUnhandledException` to log. A silent UI exception is
  otherwise invisible and will cost you hours. (Done — see `App.xaml.cs`.)
- `StaticResource` inside a **merged dictionary** cannot resolve a key declared in the
  **parent** dictionary. Declare a converter/resource in the *same* dictionary that uses it,
  not as a sibling of `MergedDictionaries`. `DynamicResource` resolves later and differently —
  know which you need.

---

## 4. Docking (AvalonDock) show/hide is a minefield — recreate, don't restore

**Defects:** hidden panes came back at `0x0`; panes hidden in a *previous session* could not be
restored at all; pruning "empty" containers deleted the pane's restore target.

**Facts established by probing the real framework (not by reasoning about it):**
- `LayoutAnchorable.Show()` returns a pane to the container it *remembers* being taken from.
  That memory is set by `Hide()` at **runtime** and is **not persisted** to `layout.xml` — so a
  pane hidden last session has no home, and `Show()` **no-ops silently**.
- A **closed** anchorable reports `IsVisible == true` while detached from the layout. Never use
  `IsVisible` alone as proof a pane is on screen — also check the parent is a live
  `LayoutAnchorablePane`.
- `Hide()` leaves an **empty container** behind; it measures zero in one axis and is a valid
  docking target. Deleting it before `Show()` sends the pane into a zero-width slot. Deleting it
  is fine *after* the pane has a real home.
- A re-docked pane is star-sized with a 25px minimum and collapses to a hairline against the
  document well. Re-assert its factory `DockWidth`/`DockHeight` after docking.

**Rule adopted:** to show a tool pane, if it is genuinely docked just focus it; otherwise
**erase every trace (hidden set, panes, empty containers) and build a fresh `LayoutAnchorable`
at its factory edge.** A fresh anchorable has no broken history to inherit — the only path that
renders correctly regardless of how the pane was removed. See `PaneVisibilityController`.

Also handle **auto-hide** (`IsAutoHidden`): a pinned pane is a fly-out, a distinct state from
hidden — un-pin it before rebuilding or you get a duplicate on the edge strip.

---

## 5. Show a pane with an explicit request, not a property side effect

**Defect:** `View > Pane` appeared dead; a pane reporting `IsVisible == true` while auto-hidden
would toggle *off* on the first click.

**Cause:** showing a pane was a **side effect** of setting `ToolPaneViewModel.IsVisible = true`
and hoping a `PropertyChanged` listener reacted. It fails whenever the flag already holds the
value (the setter suppresses the notification), and a forced `false→true` flip calls `Hide()`
in between.

**Rule:** model an action as an **explicit event/method** (`pane.RequestShow()`), never as a
property whose change notification is expected to carry the intent. Keep `IsVisible` as a
one-way **reflection** of the dock so the menu tick stays truthful — it reflects state, it does
not drive it.

---

## 6. Window chrome, DPI, and maximise

- `WindowStyle=None` + `WindowChrome` maximises to the full **monitor**, hiding the footer
  under the taskbar. Handle `WM_GETMINMAXINFO` with `MonitorFromWindow` + `GetMonitorInfo`
  (per-monitor correct). A margin hack is not multi-monitor safe.
- Menu/buttons in the caption need `WindowChrome.IsHitTestVisibleInChrome="True"` or the drag
  region eats their clicks.
- This is a **200%-DPI** development machine. Keep it in mind when reasoning about coordinates.

---

## 7. How to test UI logic — assured vs unreliable

Proven across these sessions:

**Assured (use these):**
- **Logic in plain, WPF-free classes** with unit tests (`net8.0` target so WPF is
  *unreachable* — a compile-time seam). Most policy belongs here; the UI stays a thin shell.
- **In-app self-tests** that invoke the *real* command objects and measure *real* geometry
  (`VisualTreeHelper`), triggered by an env var. Deterministic, no synthetic input.
- **Always-on file diagnostics** of the real path (`Diag` → `%APPDATA%\CanDoIt\TestStudio\
  diag.log`). This is what finally located the inert-menu bug — the running app recorded what a
  real gesture did. Keep it.
- **STA integration tests**: spin up a real `DockingManager` on an STA thread, drive
  `Hide()`/`Show()`, assert on the layout tree and `ActualWidth`. Runs headless in CI.

**Unreliable (avoid):**
- **Synthetic input / UI-automation invoke** to drive the app under test. Defeated here by the
  Win32 foreground lock, DPI coordinate spaces, and focus — all environmental, none in the code.
  It produces false negatives that send you "fixing" things that aren't broken.
- **Model-only assertions** as proof of rendering (see §0).

**The durable rule:** when logic sits behind a fragile framework (AvalonDock, WPF menus),
don't test through the mouse — **instrument the real path and read what actually happened.**

---

## Checklist before shipping a UI change

- [ ] Restyled via setters; no behavioural `ControlTemplate` was replaced (§2).
- [ ] Menu actions dispatched by the bubbling handler, verified by a real click in the log (§1).
- [ ] `StaticResource` keys resolve in their own dictionary; unhandled-exception logging on (§3).
- [ ] Pane show/hide verified from a **fresh layout AND a restored `layout.xml`** (§4).
- [ ] Verified against **rendered pixels**, not just the model (§0).
- [ ] Footer/status feedback lets a human confirm the outcome at a glance.
