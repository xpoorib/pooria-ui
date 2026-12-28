# demos/gallery.por — every POORIA UI widget in one window.
#
# Run:  bin/por-pui run demos/gallery.por
# Env:  POORIA_UI_SHOT=path.png  → save a screenshot before the loop
#       POORIA_UI_SMOKE_FRAMES=N → exit after N frames (CI)

use "../src/ui".
use Conversion.
use Collections.
use Files.
use Strings.

let app be ui.app("POORIA UI — Gallery", 760, 660).

# ---- menubar -------------------------------------------------------------
let mb as Int be ui.add(app, "menubar", {}).
let m_file as Int be ui.add(mb, "menu", {"text": "File"}).
let mi_open as Int be ui.add(m_file, "menuitem", {"text": "Open…", "accel": "Ctrl+O"}).
let mi_save as Int be ui.add(m_file, "menuitem", {"text": "Save", "accel": "Ctrl+S"}).
let mi_sep as Int be ui.add(m_file, "menuitem", {"separator": true}).
let mi_quit as Int be ui.add(m_file, "menuitem", {"text": "Quit", "accel": "Ctrl+Q"}).
let m_help as Int be ui.add(mb, "menu", {"text": "Help"}).
let mi_about as Int be ui.add(m_help, "menuitem", {"text": "About Gallery"}).

let status as Int be 0.

function say(t as Text) as Void
  ui.set_prop(status, "text", t).
end

ui.on(mi_open, "menu", function(ev as Map[Any, Any]) as Void
  say("File ▸ Open (accelerator fired)").
end).
ui.on(mi_save, "menu", function(ev as Map[Any, Any]) as Void
  say("File ▸ Save").
end).
ui.on(mi_quit, "menu", function(ev as Map[Any, Any]) as Void
  ui.quit(app).
end).
ui.on(mi_about, "menu", function(ev as Map[Any, Any]) as Void
  let n as Int be ui.message(app, "About", "POORIA UI gallery — every widget kind.", ["OK"]).
  say("About closed with button " + to_text(n)).
end).

# ---- content -------------------------------------------------------------
let body as Int be ui.view(app, {"kind": "vbox", "props": {"gap": 8, "padding": 10.0, "grow": 1}}).

let head as Int be ui.view(body, {"kind": "hbox", "props": {"gap": 8, "grow": 0}}).
let title as Int be ui.view(head, {"kind": "label", "props": {
  "text": "POORIA UI  ·  سلام دنیا  ·  你好", "font_size": 20.0, "bold": true, "grow": 1
}}).
let theme_btn as Int be ui.view(head, {"kind": "button", "props": {"text": "Toggle theme"}}).
ui.on(theme_btn, "click", function(ev as Map[Any, Any]) as Void
  if ui.get_prop(app, "theme") == "dark" then
    ui.set_prop(app, "theme", "light").
  else
    ui.set_prop(app, "theme", "dark").
  end
end).

# buttons / checkboxes / radios
let row1 as Int be ui.view(body, {"kind": "hbox", "props": {"gap": 10, "grow": 0}}).
let b_ok as Int be ui.view(row1, {"kind": "button", "props": {"text": "Primary"}}).
let b_no as Int be ui.view(row1, {"kind": "button", "props": {"text": "Disabled", "enabled": false}}).
let cb as Int be ui.view(row1, {"kind": "checkbox", "props": {"text": "Check me", "checked": true}}).
let r1 as Int be ui.view(row1, {"kind": "radio", "props": {"text": "Option A", "checked": true}}).
let r2 as Int be ui.view(row1, {"kind": "radio", "props": {"text": "Option B"}}).
ui.on(b_ok, "click", function(ev as Map[Any, Any]) as Void
  say("Primary clicked").
end).
ui.on(cb, "toggle", function(ev as Map[Any, Any]) as Void
  say("checkbox = " + to_text(Conversion.expect_bool(ev["checked"]))).
end).
ui.on(r2, "toggle", function(ev as Map[Any, Any]) as Void
  say("radio B selected").
end).

# slider + progress + live label
let row2 as Int be ui.view(body, {"kind": "hbox", "props": {"gap": 10, "grow": 0}}).
let slider as Int be ui.view(row2, {"kind": "slider", "props": {
  "value": 60.0, "min": 0.0, "max": 100.0, "grow": 1
}}).
let prog as Int be ui.view(row2, {"kind": "progress", "props": {"value": 60.0, "grow": 1}}).
let pct as Int be ui.view(row2, {"kind": "label", "props": {"text": "60%", "width": 56.0}}).
ui.on(slider, "input", function(ev as Map[Any, Any]) as Void
  let v as Num be Conversion.expect_num(ev["value"]).
  ui.set_prop(prog, "value", v).
  ui.set_prop(pct, "text", to_text(v) + "%").
end).

# inputs + dropdown
let row3 as Int be ui.view(body, {"kind": "hbox", "props": {"gap": 10, "grow": 0}}).
let inp as Int be ui.view(row3, {"kind": "input", "props": {
  "placeholder": "Type something…", "grow": 1
}}).
let pwd as Int be ui.view(row3, {"kind": "input", "props": {
  "placeholder": "password", "password": true, "width": 130.0
}}).
let dd as Int be ui.view(row3, {"kind": "dropdown", "props": {
  "items": ["Alpha", "Beta", "گاما", "Delta"], "width": 130.0
}}).
ui.on(inp, "input", function(ev as Map[Any, Any]) as Void
  say("input: " + Conversion.expect_text(ev["text"])).
end).
ui.on(dd, "select", function(ev as Map[Any, Any]) as Void
  say("dropdown #" + to_text(Conversion.expect_int(ev["index"]))).
end).

let sep as Int be ui.view(body, {"kind": "separator", "props": {"separator": true, "grow": 0}}).

# tabs: list page + table page
let tabs as Int be ui.view(body, {"kind": "tabs", "props": {"grow": 1, "shrink": 1}}).
let p1 as Int be ui.view(tabs, {"kind": "tab", "props": {"text": "List", "grow": 1}, "children": [
  {"kind": "list", "props": {
    "items": ["First item", "Second item", "سوم", "Fourth item", "Fifth item"],
    "grow": 1
  }}
]}).
let p2 as Int be ui.view(tabs, {"kind": "tab", "props": {"text": "Table", "grow": 1}, "children": [
  {"kind": "table", "props": {
    "columns": ["Name", "Qty", "قیمت"],
    "rows": [
      ["Apples", "12", "3.50"],
      ["Bananas", "7", "1.20"],
      ["Cherries", "24", "9.90"],
      ["Dates", "5", "4.10"]
    ],
    "grow": 1
  }}
]}).

# tree + canvas side by side
let row4 as Int be ui.view(body, {"kind": "hbox", "props": {"gap": 10, "grow": 1, "shrink": 1}}).
let tree as Int be ui.view(row4, {"kind": "tree", "props": {
  "grow": 1, "items": [
    {"text": "src", "expanded": true, "children": [
      {"text": "ui.por"},
      {"text": "widgets", "children": [{"text": "button.por"}, {"text": "input.por"}]}
    ]},
    {"text": "tests", "children": [{"text": "ui_core_test.por"}]},
    {"text": "دموها", "children": [{"text": "calculator.por"}, {"text": "gallery.por"}]}
  ]
}}).
let cv as Int be ui.view(row4, {"kind": "canvas", "props": {"grow": 1, "width": 300.0, "height": 170.0}}).
ui.canvas(cv, [
  {"op": "rect", "x": 12.0, "y": 12.0, "w": 70.0, "h": 44.0, "r": 8.0, "fill": "#3b82f6"},
  {"op": "circle", "x": 130.0, "y": 34.0, "r": 20.0, "fill": "#22c55e"},
  {"op": "line", "x": 170.0, "y": 60.0, "x2": 285.0, "y2": 14.0, "stroke": "#f59e0b", "lw": 3.0},
  {"op": "polyline", "points": [[12.0, 90.0], [60.0, 70.0], [110.0, 100.0], [170.0, 66.0], [230.0, 84.0]], "stroke": "#a78bfa", "lw": 2.0},
  {"op": "text", "x": 12.0, "y": 130.0, "text": "canvas متن سلام", "size": 15.0, "fill": "#e5e7eb"}
]).
ui.on(cv, "click", function(ev as Map[Any, Any]) as Void
  say("canvas click @ " + to_text(Conversion.expect_int(ev["x"])) + "," + to_text(Conversion.expect_int(ev["y"]))).
end).

# status bar
set status to ui.view(body, {"kind": "label", "props": {
  "text": "Ready — menus, accelerators, tabs and RTL are live.", "grow": 0
}}).

# focus something sensible
ui.focus(inp).

# optional screenshot for docs/CI
let shot as Text be Files.env("POORIA_UI_SHOT").
if len(shot) > 0 then
  for i from 0 to 4 do
    let evs as List[Any] be ui.pump(app).
    ui.render(app).
  end
  ui.screenshot(app, shot).
end

ui.run(app).
