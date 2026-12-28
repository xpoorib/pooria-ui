# POORIA UI — API reference

```por
use ui.
```

All functions live in the `ui` module (package main: `src/ui.pooria`).
Handles (`app`, widget ids) are `Int`s. Unknown property names raise a
`fault` (fail-loud), so only use keys from this document.

---

## 1. Runtime

| Function | Signature | Description |
| --- | --- | --- |
| `ui.version` | `() as Text` | UI layer version string. |
| `ui.app` | `(title as Text, width as Int, height as Int) as Int` | Create the application window; returns the app handle. Call once, first. |
| `ui.quit` | `(app as Int) as Void` | Stop the event loop (`running` → false). |
| `ui.running` | `(app as Int) as Bool` | Whether the window is open. |
| `ui.pump` | `(app as Int) as List[Any]` | Poll OS events → list of event maps (also advances animations). |
| `ui.render` | `(app as Int) as Void` | Lay out + draw one frame. |
| `ui.run` | `(app as Int) as Void` | Main loop: `pump` → `dispatch` each event → `render`, until closed. |
| `ui.root` | `(app as Int) as Int` | Root widget id (parent for top-level views). |

Manual loop (when you need custom control):

```por
while ui.running(app) do
  let evs as List[Any] be ui.pump(app).
  for ev in evs do
    ui.dispatch(ev).
  end
  ui.render(app).
end
```

Environment: `POORIA_UI_SMOKE_FRAMES=N` auto-quits after N frames (CI);
`SDL_VIDEODRIVER=dummy` runs headless.

## 2. Building UI

### `ui.add(parent, kind, opts) as Int`

Low-level: create one widget of `kind` under `parent` with property map
`opts`. Returns widget id.

### `ui.view(parent, spec) as Int`

Declarative subtree:

```por
let row as Int be ui.view(body, {"kind": "hbox", "props": {"gap": 8.0}, "children": [
  {"kind": "label", "props": {"text": "Name"}},
  {"kind": "input", "props": {"grow": 1}}
]}).
```

`spec` = `{"kind": Text, "props": Map, "children": List[spec]}` —
`props`/`children` optional. Returns the id of the created node.

### `ui.remove(w)` / `ui.clear(w)`

`remove` destroys a widget (and children); `clear` removes all children
of `w`.

### `ui.set_prop(target, key, value)` / `ui.get_prop(target, key)`

`target` may be a **widget id** or the **app handle** (app-level keys:
`title`, `theme`, `theme_colors`, `direction`, `font`, `font_size`, `bg`,
`width`, `height`). Getters return the stored value (`Int`/`Num`/`Text`/
`Bool`/`List` as appropriate). Numeric getters: `font_size`, `radius`,
`gap`, `border_width`, `step`, `padding` (plus `x`, `y`,
`content_width`, `content_height` as `Num`).

## 3. Events

```por
ui.on(widget_id, "click", function(ev as Map[Any, Any]) as Void
  …
end).
ui.off_all().          # drop every handler (tests)
```

`run`/`dispatch` route each event map to the handler registered for
`(event.widget, event.type)`. Handlers receive the whole event map.

| Type | Raised by | Payload keys |
| --- | --- | --- |
| `close` | window close button | `widget` (app) |
| `resize` | window resize | `width`, `height` |
| `click` | mouse press+release on widget | `x`, `y` (window coords), `button` |
| `dblclick` | double click (list/table/tree rows < 400 ms) | `x`, `y` |
| `input` | text change in input, slider drag | `text` (input) / `value` (slider) |
| `change` | committed value change (input enter/blur, slider release) | `text` / `value` |
| `toggle` | checkbox/radio | `checked` |
| `select` | list/dropdown/table/tree selection | `index` (list/table), tree: `id` |
| `expand` | tree expand/collapse | `id`, `expanded` |
| `sort` | table header click | `col` (column index) |
| `menu` | menu item / accelerator | `key` (accel string, e.g. `"Ctrl+O"`) |
| `key` | raw key (when not consumed by toolkit) | `key`, `mods`, `down` |
| `text` | text input (when focus is not an input) | `text` |
| `wheel` | scroll wheel over widget | `dx`, `dy` |
| `focus` | focus change | `gained` |
| `anim` | animation finished | `id` |
| `drop` | file dropped on window | `path` |
| `move` | pointer move | `x`, `y`, `down` |

`mods` bitmask: `1` Shift, `2` Ctrl, `4` Alt, `8` Meta/Cmd.

**Consumed by the toolkit (no `key` event):** input editing keys while
an input is focused, menu navigation while a menu is open, Tab focus
traversal, and menu accelerators (those surface as `menu` instead).
Accelerators are disabled while a modal dialog is open.

## 4. Focus & text

| Function | Signature | Notes |
| --- | --- | --- |
| `ui.focus` | `(w as Int) as Void` | Move focus to widget. |
| `ui.focused` | `(app as Int) as Int` | Currently focused widget id (0 = none). |
| `ui.text_width` | `(app as Int, text as Text, size as Int) as Int` | Advance width in pixels at `size` px. |

Tab / Shift+Tab cycle focus; inside a modal dialog traversal is scoped
to the dialog.

## 5. Clipboard & dialogs

```por
let t as Text be ui.clipboard(app).
ui.set_clipboard(app, "copied text").

# returns button index (0-based) or -1 when dismissed; default ["OK"]
let idx as Int be ui.message(app, "Title", "Message text", ["OK", "Cancel"]).

# mode: "open" | "save" | "select" (directory); "" = cancelled
# filters: "Label:*.ext" entries, e.g. ["Text:*.txt", "All:.*"]
let path as Text be ui.file_dialog(app, "open", "Open…", "", ["All:.*"]).
```

Dialogs run a nested pump+render loop and block until dismissed
(modal: outside clicks hit the backdrop, accelerators suspended).

## 6. Animation

```por
let id as Int be ui.animate(w, "width", 40.0, 240.0, 300, "in_out").
```

- `key` — widget property to tween (numeric: `width`, `height`, `value`,
  `opacity`-style numeric props, `x`, `y`, `radius`, …).
- `start`/`target` — from/to values (`Num`).
- `dur` — milliseconds.
- `easing` — `"linear"`, `"in"`, `"out"`, `"in_out"`.
- Returns an animation id; a new `animate` with the same widget+key
  replaces the running one. Finished → `anim` event (`id`).
- `ui.anim_running(app) as Int` — count of live animations.

Animations tick inside `pump`; `EV_ANIM` is queued during `render`, so
dispatch it on the next pump.

## 7. Canvas

```por
ui.canvas(w, ops).
```

`ops` is a list of maps; each needs `"op"`:

| op | keys |
| --- | --- |
| `rect` | `x`, `y`, `w`, `h`, `fill`, `radius` |
| `line` | `x`, `y`, `x2`, `y2`, `color`, `w` |
| `circle` | `cx`, `cy`, `r`, `fill` / `color`, `w` |
| `poly` | `points` (`[[x,y], …]`), `fill`, `color`, `w` |
| `polyline` | `points`, `color`, `w` |
| `text` | `x`, `y`, `text`, `size`, `fill`, `weight` (0 normal / 1 bold), `align` |
| `image` | `x`, `y`, `w`, `h`, `path` |
| `clip` | `x`, `y`, `w`, `h` |
| `unclip` | — |

Colors: `"#rgb"`, `"#rrggbb"`, `"#rrggbbaa"` strings. Absent `x`/`y`
keep the previous pen position; absent `fill` uses the widget's
foreground. Rebuild the op list whenever state changes (cheap for
hundreds of ops).

```por
ui.screenshot(app, "/tmp/shot.png").   # .png or .bmp
```

## 8. Accessibility

```por
let tree as List[Any] be ui.access_tree(app).
```

Depth-first list of `{role, name, focused, …}` nodes for the current
widget tree (used by tests and future AT bridges).

## 9. Reactive store

```por
let st be ui.store().
ui.store_set(st, "count", 0).
let v be ui.store_get(st, "count").        # nil if missing

ui.subscribe(st, function(s as Store) as Void
  … # called synchronously on every store_set
end).
ui.notify(st).

ui.bind(label_widget, st, "count", "text").  # store[key] → widget prop
```

`bind` applies the current value immediately, then re-applies it on
every `store_set`. `store_set` bumps `version` and notifies all
subscribers synchronously.

## 10. Widget kinds

`root`, `box`/`vbox`/`hbox` (via `direction`), `scroll`, `spacer`,
`label`, `button`, `input`, `checkbox`, `radio`, `slider`, `progress`,
`separator`, `image`, `canvas`, `list`, `dropdown`, `table`, `tree`,
`tabs`, `tab`, `menubar`, `menu`, `menuitem`.

Containers: `vbox`/`hbox`/`box`/`root`/`tab`/`scroll` hold `children`.
`tabs` holds `tab` pages; `menubar` holds `menu` titles; `menu` holds
`menuitem`s (popup when opened).

## 11. Properties

**Text:** `text`, `placeholder`, `title` (menuitem), `accel`
(menuitem, e.g. `"Ctrl+S"`), `source` (image path).

**Booleans:** `visible`, `enabled`, `checked`, `focusable`, `password`,
`readonly`, `bold`, `absolute`, `wrap`, `separator`, `clip`.

**Numbers (`Num` or `Int`):** `value`, `min`, `max`, `step`, `width`,
`height`, `min_width`, `min_height`, `max_width`, `max_height`,
`padding`, `gap`, `radius`, `font_size`, `border_width`, `x`, `y`,
`scroll_x`, `scroll_y`.

**Int, kind-dispatched:** `grow`, `shrink` (layout weights), `selected`
(tabs index / list·table·tree row).

**Enums:** `align` = `stretch|start|center|end`; `justify` =
`start|center|end|space_between`; `direction` = `vertical|horizontal`.

**Colors:** `color`, `bg`, `border_color` (`"#rrggbb[aa]"`).

**Collections:**
- `items` → `dropdown` (list of texts), `tree` (nested maps:
  `{"text": …, "children": […], "expanded": bool}`), `list` (texts).
- `rows` / `items` → `table` / `list`: flat `List[Text]` or
  `List[List]` (rows of cells; any values, rendered with `to_text`).
- `columns` → `table` (`List[Text]` header). `rows` and `columns` may
  arrive in any order (map literal order is unspecified).

**App-level:** `title`, `theme` (`"dark"|"light"`), `theme_colors`
(map of palette overrides), `direction` (`"ltr"|"rtl"`), `font`,
`font_size`, `bg`, `width`, `height`.

**Value ranges:** `slider`/`progress` use `min`/`max`; when `min < 0` it
defaults to 0 and when `max < 0` it defaults to 100 — i.e. `value` is
0..100 unless you set an explicit range.

**Getters:** `kind`, `hovered`, `focused`, `x`, `y`,
`content_width`, `content_height`, `selected`, `items`, `text`,
`font_size`, `radius`, `gap`, `border_width`, `step`, `padding`.

## 12. Menus & accelerators

```por
let mb as Int be ui.view(app, {"kind": "menubar", "children": [
  {"kind": "menu", "props": {"text": "File"}, "children": [
    {"kind": "menuitem", "props": {"title": "Open…", "accel": "Ctrl+O"}},
    {"kind": "menuitem", "props": {"title": "Quit", "accel": "Ctrl+Q"}}
  ]}
]}).

ui.on(app, "menu", function(ev as Map[Any, Any]) as Void
  if Conversion.expect_text(ev["key"]) == "Ctrl+Q" then ui.quit(app). end
end).
```

Accelerators fire anywhere (no menu open, no modal). Menu item without
`accel` fires only via the menu UI.

## 13. Themes

```por
ui.set_prop(app, "theme", "light").
ui.set_prop(app, "theme", "dark").
ui.set_prop(app, "theme_colors", {"panel": "#101828", "text": "#e5e7eb"}).
```

Built-in dark/light palettes cover panel, panel-alt, text, dim text,
border, accent, selection, hover, danger. Per-widget: `bg`, `color`,
`border_color`.

## 14. Unicode / RTL

Text is shaped with HarfBuzz and bidi-resolved with FriBidi. Persian and
other RTL strings render correctly inside all text-bearing widgets; the
window `direction` (`"rtl"`) mirrors horizontal layouts. Font fallback
walks `$POORIA_UI_FONT` (colon/`;`-separated list) then curated
candidates (DejaVu, Noto, Liberation, CJK, Segoe UI, PingFang, …).

## 15. Errors

Native faults raise POORIA `fault` errors with a `ui_*:` prefix, e.g.
`fault: ui_get: unknown property 'foo'`, `fault: ui_add: unknown option
'pad'`. Use `attempt … rescue` around dynamic property access.
