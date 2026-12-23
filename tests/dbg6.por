use "../src/ui".
use Conversion.
use Files.
let app be ui.app("dbg6", 720, 500).
let mb as Int be ui.view(app, {"kind": "menubar", "children": [
  {"kind": "menu", "props": {"text": "File"}, "children": [
    {"kind": "menuitem", "props": {"title": "Quit"}}
  ]}
]}).
let body as Int be ui.view(app, {"kind": "vbox", "props": {"grow": 1, "gap": 6.0}}).
let bar as Int be ui.view(body, {"kind": "hbox", "props": {"gap": 6.0, "height": 32.0}}).
let inp as Int be ui.view(bar, {"kind": "input", "props": {"grow": 1}}).
let btn as Int be ui.view(bar, {"kind": "button", "props": {"text": "Go"}}).
let lst as Int be ui.view(body, {"kind": "list", "props": {"grow": 1, "items": ["a","b","c"]}}).
let st as Int be ui.view(body, {"kind": "label", "props": {"height": 24.0, "text": "status"}}).
for i from 0 to 2 do
  let e be ui.pump(app).
  ui.render(app).
end
for each in [mb, body, bar, inp, btn, lst, st] do
  print(to_text(each) + ": x=" + to_text(ui.get_prop(each, "x")) +
    " y=" + to_text(ui.get_prop(each, "y")) +
    " w=" + to_text(ui.get_prop(each, "width")) +
    " h=" + to_text(ui.get_prop(each, "height"))).
end
ui.quit(app).
