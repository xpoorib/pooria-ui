# tests/ui_core_test.por — headless core coverage for POORIA UI.
# Runs with a real window on desktops and under SDL_VIDEODRIVER=dummy in CI.

use "../src/ui".
use Conversion.
use Collections.

assert(len(ui.version()) > 0, "version reported").

# ---- app lifecycle -------------------------------------------------------
let app be ui.app("UI core test", 640, 480).
assert(app > 0, "app handle").
let rt be ui.root(app).
assert(rt > 0, "root handle").
assert(ui.running(app) == true, "running after create").

# ---- declarative tree + property roundtrip -------------------------------
let tree_id be ui.view(app, {
  "kind": "vbox",
  "props": {"gap": 8, "padding": 12},
  "children": [
    {"kind": "label", "props": {"text": "Hello 你好 سلام"}},
    {"kind": "button", "props": {"text": "OK"}},
    {"kind": "checkbox", "props": {"text": "flag", "checked": true}},
    {"kind": "input", "props": {"placeholder": "type here"}},
    {"kind": "slider", "props": {"value": 40.0, "min": 0.0, "max": 100.0}},
    {"kind": "hbox", "children": [
      {"kind": "progress", "props": {"value": 0.5}},
      {"kind": "separator", "props": {"separator": true}}
    ]}
  ]
}).
assert(tree_id > 0, "view built").

let at be ui.access_tree(app).
assert(len(at) >= 1, "access tree root").
let node0 as Map[Any, Any] be Conversion.expect_map(at[0]).
assert(Conversion.expect_text(node0["role"]) == "root", "root role").

# find the button in the access tree
function find_role(nodes as List[Any], role as Text) as Int
  for n in nodes do
    let m as Map[Any, Any] be Conversion.expect_map(n).
    if Conversion.expect_text(m["role"]) == role then
      return Conversion.expect_int(m["id"]).
    end
    if Collections.has(m, "children") then
      let found as Int be find_role(Conversion.expect_list(m["children"]), role).
      if found > 0 then
        return found.
      end
    end
  end
  return 0.
end

let btn_id as Int be find_role(at, "button").
assert(btn_id > 0, "button found in access tree").

# ---- set/get roundtrip ---------------------------------------------------
ui.set_prop(btn_id, "text", "Push me").
assert(Conversion.expect_text(ui.get_prop(btn_id, "text")) == "Push me", "text roundtrip").

ui.set_prop(btn_id, "enabled", false).
assert(Conversion.expect_bool(ui.get_prop(btn_id, "enabled")) == false, "bool roundtrip").
ui.set_prop(btn_id, "enabled", true).

ui.set_prop(app, "title", "Retitled").
assert(Conversion.expect_text(ui.get_prop(app, "title")) == "Retitled", "app title").

# ---- synthetic event dispatch -------------------------------------------
let clicks be 0.
ui.on(btn_id, "click", function(ev as Map[Any, Any]) as Void
  set clicks to clicks + 1.
end).
ui.dispatch({"type": "click", "widget": btn_id}).
ui.dispatch({"type": "click", "widget": btn_id}).
assert(clicks == 2, "click handlers fired").

let toggles as Bool be false.
ui.on(btn_id, "toggle", function(ev as Map[Any, Any]) as Void
  set toggles to Conversion.expect_bool(ev["checked"]).
end).
ui.dispatch({"type": "toggle", "widget": btn_id, "checked": true}).
assert(toggles == true, "toggle payload").

ui.off_all().
ui.dispatch({"type": "click", "widget": btn_id}).
assert(clicks == 2, "off_all cleared handlers").

# ---- reactive store ------------------------------------------------------
let st be ui.store().
ui.store_set(st, "count", 1).
assert(Conversion.expect_int(ui.store_get(st, "count")) == 1, "store set/get").
assert(ui.store_get(st, "missing") == nil, "missing key is nil").

let hits be 0.
ui.subscribe(st, function(s as Store) as Void
  set hits to hits + 1.
end).
ui.store_set(st, "count", 2).
ui.store_set(st, "count", 3).
assert(hits == 2, "subscribe notified").

# bind: label text follows store
let blabel be ui.view(app, {"kind": "label", "props": {"text": "init"}}).
ui.bind(blabel, st, "label_text", "text").
assert(Conversion.expect_text(ui.get_prop(blabel, "text")) == "init", "bind initial (absent key keeps text)").
ui.store_set(st, "label_text", "bound!").
assert(Conversion.expect_text(ui.get_prop(blabel, "text")) == "bound!", "bind updated").

# ---- frames, animation, RTL text ----------------------------------------
assert(ui.text_width(app, "سلام دنیا", 16) > ui.text_width(app, "", 16), "persian width").
assert(ui.text_width(app, "hello", 16) > 0, "latin width").

let anim_hits be 0.
let lbl be ui.view(app, {"kind": "label", "props": {"text": "anim", "font_size": 12.0}}).
ui.on(lbl, "anim", function(ev as Map[Any, Any]) as Void
  set anim_hits to anim_hits + 1.
end).
let aid be ui.animate(lbl, "font_size", 12.0, 24.0, 1, "linear").
assert(aid > 0, "animate id").

for i from 0 to 60 do
  let evs as List[Any] be ui.pump(app).
  for e in evs do
    ui.dispatch(e).
  end
  ui.render(app).
end
# the final render may queue the completion event — drain once more
let tail as List[Any] be ui.pump(app).
for e in tail do
  ui.dispatch(e).
end
assert(anim_hits >= 1, "anim event delivered").
assert(Conversion.expect_num(ui.get_prop(lbl, "font_size")) >= 23.9, "anim applied").

# ---- focus ---------------------------------------------------------------
ui.focus(btn_id).
assert(ui.focused(app) == btn_id, "focus roundtrip").

# ---- clipboard (may be unavailable headless) -----------------------------
attempt
  ui.set_clipboard(app, "clip-data").
  assert(ui.clipboard(app) == "clip-data", "clipboard roundtrip").
rescue e as Error
  print("clipboard skipped: " + e.message).
end

# ---- teardown ------------------------------------------------------------
ui.quit(app).
assert(ui.running(app) == false, "quit stops loop").

print("ui_core_test: all assertions passed").
