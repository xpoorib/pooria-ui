# src/ui.por — POORIA UI, the official GUI framework for POORIA.
#
# Layers:
#   1. native declarations — resolved by the patched runtime (por-pui)
#   2. thin typed wrappers — the `ui.*` public surface
#   3. events              — `ui.on(widget, type, fn)` + `ui.run(app)`
#   4. declarative UI      — `ui.view(parent, spec)` builds trees from maps
#   5. reactive state      — `ui.store()` / `ui.store_set` / `ui.bind`
#
# Event types delivered to handlers (the argument is an event Map):
#   close resize click dblclick input change toggle select expand sort
#   menu key text wheel focus anim drop move
#
# Quick start:
#   use "../src/ui".
#   let app be ui.app("Hello", 400, 300).
#   let lbl be ui.view(app, {"kind": "label", "props": {"text": "سلام!"}}).
#   let btn be ui.view(app, {"kind": "button", "props": {"text": "Quit"}}).
#   ui.on(btn, "click", function(ev as Map[Any, Any]) as Void
#     ui.quit(app).
#   end).
#   ui.run(app).

use Collections.
use Conversion.

# ---------------------------------------------------------------- natives
# These names are looked up in the patched runtime's native table; the
# stock compiler accepts them too (resolution happens at run time).

native ui_version() as Text.
native ui_app(title as Text, width as Int, height as Int) as Int.
native ui_quit(app as Int) as Void.
native ui_running(app as Int) as Bool.
native ui_pump(app as Int) as List[Any].
native ui_render(app as Int) as Void.
native ui_root(app as Int) as Int.
native ui_add(parent as Int, kind as Text, opts as Map[Any, Any]) as Int.
native ui_remove(w as Int) as Void.
native ui_clear(w as Int) as Void.
native ui_set(target as Int, key as Text, value as Any) as Void.
native ui_get(target as Int, key as Text) as Any.
native ui_focus(w as Int) as Void.
native ui_focused(app as Int) as Int.
native ui_text_width(app as Int, text as Text, size as Int) as Int.
native ui_clipboard(app as Int) as Text.
native ui_set_clipboard(app as Int, text as Text) as Void.
native ui_message(app as Int, title as Text, msg as Text, buttons as List[Any]) as Int.
native ui_file_dialog(app as Int, mode as Text, title as Text, dir as Text, filters as List[Any]) as Text.
native ui_animate(w as Int, key as Text, start as Num, target as Num, dur as Int, easing as Text) as Int.
native ui_anim_running(app as Int) as Int.
native ui_canvas(w as Int, ops as List[Any]) as Void.
native ui_screenshot(app as Int, path as Text) as Void.
native ui_access_tree(app as Int) as List[Any].

# ------------------------------------------------------------ 2. wrappers

function version() as Text
  return ui_version().
end

function app(title as Text, width as Int, height as Int) as Int
  return ui_app(title, width, height).
end

function quit(app as Int) as Void
  ui_quit(app).
end

function running(app as Int) as Bool
  return ui_running(app).
end

function pump(app as Int) as List[Any]
  return ui_pump(app).
end

function render(app as Int) as Void
  ui_render(app).
end

function root(app as Int) as Int
  return ui_root(app).
end

function add(parent as Int, kind as Text, opts as Map[Any, Any]) as Int
  return ui_add(parent, kind, opts).
end

function remove(w as Int) as Void
  ui_remove(w).
end

function clear(w as Int) as Void
  ui_clear(w).
end

function set_prop(target as Int, key as Text, value as Any) as Void
  ui_set(target, key, value).
end

function get_prop(target as Int, key as Text) as Any
  return ui_get(target, key).
end

function focus(w as Int) as Void
  ui_focus(w).
end

function focused(app as Int) as Int
  return ui_focused(app).
end

function text_width(app as Int, text as Text, size as Int) as Int
  return ui_text_width(app, text, size).
end

function clipboard(app as Int) as Text
  return ui_clipboard(app).
end

function set_clipboard(app as Int, text as Text) as Void
  ui_set_clipboard(app, text).
end

# Returns the pressed button's index (0-based), or -1 on cancel/escape.
function message(app as Int, title as Text, msg as Text, buttons as List[Any]) as Int
  return ui_message(app, title, msg, buttons).
end

# mode: "open" | "save" | "dir"; returns the chosen path, "" on cancel.
function file_dialog(app as Int, mode as Text, title as Text, dir as Text, filters as List[Any]) as Text
  return ui_file_dialog(app, mode, title, dir, filters).
end

# easing: "linear" | "in" | "out" | "in_out"; returns the animation id.
function animate(w as Int, key as Text, start as Num, target as Num, dur as Int, easing as Text) as Int
  return ui_animate(w, key, start, target, dur, easing).
end

function anim_running(app as Int) as Int
  return ui_anim_running(app).
end

function canvas(w as Int, ops as List[Any]) as Void
  ui_canvas(w, ops).
end

function screenshot(app as Int, path as Text) as Void
  ui_screenshot(app, path).
end

function access_tree(app as Int) as List[Any]
  return ui_access_tree(app).
end

# ------------------------------------------------------------- 3. events

# widget id → (event type → handler). Handlers receive the event Map.
let handlers as Map[Int, Map[Text, Func]] be {}.

# Register `fn` for event `ty` on widget `w`.
# ty is one of: click dblclick input change toggle select expand sort menu
# key text wheel focus anim drop move (plus close/resize on widget 0).
function on(w as Int, ty as Text, fn as Func) as Void
  let slot as Map[Text, Func] be {}.
  if Collections.has(handlers, w) then
    set slot to handlers[w].
  end
  set slot[ty] to fn.
  set handlers[w] to slot.
end

# Drop every registered handler (useful between test cases).
function off_all() as Void
  set handlers to {}.
end

function dispatch(ev as Any) as Void
  let m as Map[Any, Any] be Conversion.expect_map(ev).
  let ty as Text be Conversion.expect_text(m["type"]).
  let wid as Int be Conversion.expect_int(m["widget"]).
  if Collections.has(handlers, wid) then
    let slot as Map[Text, Func] be handlers[wid].
    if Collections.has(slot, ty) then
      let fn as Func be slot[ty].
      fn(m).
    end
  end
end

# The standard main loop: pump → dispatch → render until the window closes.
function run(app as Int) as Void
  while ui_running(app) do
    let evs as List[Any] be ui_pump(app).
    for ev in evs do
      dispatch(ev).
    end
    ui_render(app).
  end
end

# -------------------------------------------------------- 4. declarative

# Build a widget subtree from a spec map:
#   {"kind": "vbox", "props": {...}, "children": [spec, ...]}
# `props` keys are the ui.set_prop keys (text, value, checked, ...).
# Returns the new widget id.
function view(parent as Int, spec as Map[Any, Any]) as Int
  let kind as Text be Conversion.expect_text(spec["kind"]).
  let opts as Map[Any, Any] be {}.
  if Collections.has(spec, "props") then
    set opts to Conversion.expect_map(spec["props"]).
  end
  let w as Int be ui_add(parent, kind, opts).
  if Collections.has(spec, "children") then
    let kids as List[Any] be Conversion.expect_list(spec["children"]).
    for k in kids do
      let child as Map[Any, Any] be Conversion.expect_map(k).
      view(w, child).
    end
  end
  return w.
end

# ------------------------------------------------------- 5. reactive state

# A tiny observable store. `data` holds the values; every store_set
# notifies all subscribers synchronously.
type Store { data as Map[Text, Any], version as Int, subs as List[Func] }

function store() as Store
  return Store { data: {}, version: 0, subs: [] }.
end

function store_set(s as Store, key as Text, value as Any) as Void
  set s.data[key] to value.
  set s.version to s.version + 1.
  notify(s).
end

# Returns the stored value, or nil when the key was never set.
function store_get(s as Store, key as Text) as Any
  if not Collections.has(s.data, key) then
    return nil.
  end
  return s.data[key].
end

function subscribe(s as Store, fn as Func) as Void
  Collections.push(s.subs, fn).
end

function notify(s as Store) as Void
  for f in s.subs do
    f(s).
  end
end

# Keep `prop` of widget `w` in sync with `s[key]` (initial value applied
# immediately; later store_set calls update the widget automatically).
function bind(w as Int, s as Store, key as Text, prop as Text) as Void
  subscribe(s, function(st as Store) as Void
    if Collections.has(st.data, key) then
      ui_set(w, prop, st.data[key]).
    end
  end).
  if Collections.has(s.data, key) then
    ui_set(w, prop, s.data[key]).
  end
end
