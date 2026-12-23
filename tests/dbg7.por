use "../src/ui".
use Conversion.
use Files.
use Collections.
let app be ui.app("dbg7", 720, 500).
let mb as Int be ui.view(app, {"kind": "menubar", "children": [
  {"kind": "menu", "props": {"text": "File"}, "children": [
    {"kind": "menuitem", "props": {"title": "New Folder"}}
  ]}
]}).
let body as Int be ui.view(app, {"kind": "vbox", "props": {"grow": 1, "gap": 6.0}}).
let bar as Int be ui.view(body, {"kind": "hbox", "props": {"gap": 6.0, "height": 32.0}}).
let inp as Int be ui.view(bar, {"kind": "input", "props": {"grow": 1, "placeholder": "Path"}}).
let b1 as Int be ui.view(bar, {"kind": "button", "props": {"text": "Go"}}).
let b2 as Int be ui.view(bar, {"kind": "button", "props": {"text": "Up"}}).
let b3 as Int be ui.view(bar, {"kind": "button", "props": {"text": "New Folder"}}).
let lst as Int be ui.view(body, {"kind": "list", "props": {"grow": 1}}).
let st as Int be ui.view(body, {"kind": "label", "props": {"height": 24.0, "font_size": 12.0, "text": "s"}}).
let items as List[Any] be [].
let i as Int be 0.
while i < 16 do
  Collections.push(items, "entry " + to_text(i)).
  set i to i + 1.
end
ui.set_prop(lst, "items", items).
for i from 0 to 2 do
  let e be ui.pump(app).
  ui.render(app).
end
for each in [mb, body, bar, inp, lst, st] do
  print(to_text(each) + ": y=" + to_text(ui.get_prop(each, "y")) +
    " h=" + to_text(ui.get_prop(each, "height"))).
end
ui.quit(app).
