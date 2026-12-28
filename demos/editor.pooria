# demos/editor.por — a small text editor built on POORIA UI.
# Features: cursor movement, text editing, multi-line paste, open/save
# dialogs, mouse caret placement, wheel scrolling, File menu + accelerators.

use "../src/ui".
use Conversion.
use Collections.
use Strings.
use Math.
use Files.

let app be ui.app("Editor — POORIA UI", 720, 520).

let lines as List[Any] be [
  "Welcome to the POORIA editor.",
  "",
  "Type to edit. Enter splits a line, Backspace joins.",
  "Ctrl+O opens a file, Ctrl+S saves, Ctrl+N starts fresh.",
  "",
  "متون فارسی هم درست نمایش داده می‌شوند."
].
let row as Int be 0.
let col as Int be 0.
let path as Text be "".
let modified as Bool be false.
let scroll as Int be 0.
let cv as Int be 0.
let status as Int be 0.
let lineh as Int be 22.
let fsize as Num be 14.0.

function cur_line() as Text
  return Conversion.expect_text(lines[row]).
end

function set_cur_line(t as Text) as Void
  set lines[row] to t.
end

function clamp_cursor() as Void
  if row < 0 then
    set row to 0.
  end
  if row >= len(lines) then
    set row to len(lines) - 1.
  end
  let n as Int be len(cur_line()).
  if col < 0 then set col to 0. end
  if col > n then set col to n. end
end

function mark_changed() as Void
  set modified to true.
end

# ---- text mutations -------------------------------------------------------

function insert_text(t as Text) as Void
  if len(t) == 0 then return. end
  let parts be Strings.split(t, "\n").
  let L as Text be cur_line().
  let before as Text be Strings.slice(L, 0, col).
  let after as Text be Strings.slice(L, col, len(L)).
  if len(parts) == 1 then
    set_cur_line(before + t + after).
    set col to col + len(t).
  else
    set_cur_line(before + Conversion.expect_text(parts[0])).
    let i as Int be 1.
    while i < len(parts) - 1 do
      Collections.push(lines, Conversion.expect_text(parts[i])).
      set i to i + 1.
    end
    let last as Text be Conversion.expect_text(parts[len(parts) - 1]).
    Collections.push(lines, last + after).
    set row to row + len(parts) - 1.
    set col to len(last).
  end
  mark_changed().
end

function newline() as Void
  let L as Text be cur_line().
  let before as Text be Strings.slice(L, 0, col).
  let after as Text be Strings.slice(L, col, len(L)).
  set_cur_line(before).
  set row to row + 1.
  let i as Int be len(lines).
  while i > row do
    set lines[i] to lines[i - 1].
    set i to i - 1.
  end
  set lines[row] to after.
  set col to 0.
  mark_changed().
end

function backspace() as Void
  if col > 0 then
    let L as Text be cur_line().
    let before as Text be Strings.slice(L, 0, col - 1).
    let after as Text be Strings.slice(L, col, len(L)).
    set_cur_line(before + after).
    set col to col - 1.
    mark_changed().
  else if row > 0 then
    let L as Text be cur_line().
    let prev as Text be Conversion.expect_text(lines[row - 1]).
    let at as Int be len(prev).
    set lines[row - 1] to prev + L.
    let i as Int be row.
    while i < len(lines) - 1 do
      set lines[i] to lines[i + 1].
      set i to i + 1.
    end
    Collections.pop(lines).
    set row to row - 1.
    set col to at.
    mark_changed().
  end
end

function delete_fwd() as Void
  let L as Text be cur_line().
  if col < len(L) then
    let before as Text be Strings.slice(L, 0, col).
    let after as Text be Strings.slice(L, col + 1, len(L)).
    set_cur_line(before + after).
    mark_changed().
  else if row < len(lines) - 1 then
    let nxt as Text be Conversion.expect_text(lines[row + 1]).
    set_cur_line(L + nxt).
    let i as Int be row + 1.
    while i < len(lines) - 1 do
      set lines[i] to lines[i + 1].
      set i to i + 1.
    end
    Collections.pop(lines).
    mark_changed().
  end
end

# ---- drawing --------------------------------------------------------------

function draw() as Void
  let theme as Text be Conversion.expect_text(ui.get_prop(app, "theme")).
  let fg as Text be "#e5e7eb".
  let dim as Text be "#6b7280".
  let caret_c as Text be "#60a5fa".
  if theme == "light" then
    set fg to "#111827".
    set dim to "#9ca3af".
    set caret_c to "#2563eb".
  end
  let hpx as Int be Math.floor(Conversion.expect_num(ui.get_prop(cv, "height"))).
  let first as Int be scroll / lineh.
  let vis as Int be hpx / lineh + 2.
  if vis < 1 then set vis to 1. end
  let last as Int be first + vis.
  if last > len(lines) then set last to len(lines). end

  let ops as List[Any] be [].
  # current-line highlight
  let cy as Int be (row - first) * lineh.
  if row >= first and row < last then
    Collections.push(ops, {"op": "rect", "x": 0.0, "y": Conversion.expect_num(cy),
      "w": 4000.0, "h": Conversion.expect_num(lineh), "fill": "#ffffff08"}).
  end
  let i as Int be first.
  while i < last do
    let y as Int be (i - first) * lineh + 3.
    let txt as Text be Conversion.expect_text(lines[i]).
    if len(txt) > 0 then
      Collections.push(ops, {"op": "text", "x": 10.0, "y": Conversion.expect_num(y),
        "text": txt, "size": fsize, "fill": fg}).
    end
    set i to i + 1.
  end
  # caret
  if row >= first and row < last then
    let pre as Text be Strings.slice(cur_line(), 0, col).
    let cx as Num be Conversion.expect_num(
      ui.text_width(app, pre, Math.floor(fsize))) + 10.0.
    let cyy as Int be (row - first) * lineh + 2.
    Collections.push(ops, {"op": "line", "x": cx, "y": Conversion.expect_num(cyy),
      "x2": cx, "y2": Conversion.expect_num(cyy + lineh - 4), "color": caret_c, "w": 1.0}).
  end
  ui.canvas(cv, ops).

  # status bar
  let p as Text be path.
  if len(p) == 0 then set p to "[unsaved]". end
  let mark as Text be "".
  if modified then set mark to " •". end
  ui.set_prop(status, "text",
    "Ln " + to_text(row + 1) + ", Col " + to_text(col + 1) + "    " + p + mark).
end

# ---- file actions ---------------------------------------------------------

function do_new() as Void
  set lines to [""].
  set row to 0.
  set col to 0.
  set path to "".
  set modified to false.
  set scroll to 0.
  draw().
end

function load_file(p as Text) as Void
  let content as Text be Files.read(p).
  set lines to Strings.split(content, "\n").
  if len(lines) == 0 then set lines to [""]. end
  set path to p.
  set modified to false.
  set row to 0.
  set col to 0.
  set scroll to 0.
  draw().
end

function do_save() as Void
  let p as Text be path.
  if len(p) == 0 then
    let picked be ui.file_dialog(app, "save", "Save as…", "", []).
    if len(Conversion.expect_text(picked)) == 0 then return. end
    set p to Conversion.expect_text(picked).
  end
  let out be [].
  let i as Int be 0.
  while i < len(lines) do
    Collections.push(out, Conversion.expect_text(lines[i]) + "\n").
    set i to i + 1.
  end
  Files.write(p, Strings.join(out, "")).
  set path to p.
  set modified to false.
  draw().
end

function do_open() as Void
  let picked be ui.file_dialog(app, "open", "Open file…", "", ["Text:*.txt", "All:.*"]).
  let p as Text be Conversion.expect_text(picked).
  if len(p) > 0 then load_file(p). end
end

# ---- UI -------------------------------------------------------------------

let menubar as Int be ui.view(app, {"kind": "menubar", "children": [
  {"kind": "menu", "props": {"text": "File"}, "children": [
    {"kind": "menuitem", "props": {"title": "New", "accel": "Ctrl+N"}},
    {"kind": "menuitem", "props": {"title": "Open…", "accel": "Ctrl+O"}},
    {"kind": "menuitem", "props": {"title": "Save", "accel": "Ctrl+S"}}
  ]},
  {"kind": "menu", "props": {"text": "Edit"}, "children": [
    {"kind": "menuitem", "props": {"title": "Copy", "accel": "Ctrl+C"}},
    {"kind": "menuitem", "props": {"title": "Paste", "accel": "Ctrl+V"}}
  ]}
]}).

let body as Int be ui.view(app, {"kind": "vbox", "props": {"grow": 1, "gap": 0.0}}).

set cv to ui.view(body, {"kind": "canvas", "props": {
  "grow": 1, "focusable": true, "padding": 0.0, "radius": 0.0}}).
set status to ui.view(body, {"kind": "label", "props": {
  "height": 24.0, "padding": 4.0, "text": "Ln 1, Col 1", "font_size": 12.0}}).

# ---- events ---------------------------------------------------------------

ui.on(cv, "text", function(ev as Map[Any, Any]) as Void
  insert_text(Conversion.expect_text(ev["text"])).
  draw().
end).

ui.on(cv, "key", function(ev as Map[Any, Any]) as Void
  let k as Text be Conversion.expect_text(ev["key"]).
  let mods as Int be Conversion.expect_int(ev["mods"]).
  let down as Bool be Conversion.expect_bool(ev["down"]).
  if not down then return. end
  let ctrl as Bool be (mods / 2) % 2 == 1.

  if k == "backspace" then backspace(). draw(). return. end
  if k == "delete" then delete_fwd(). draw(). return. end
  if k == "enter" then newline(). draw(). return. end
  if k == "left" then
    if col > 0 then set col to col - 1.
    else if row > 0 then
      set row to row - 1.
      set col to len(cur_line()).
    end
    draw(). return.
  end
  if k == "right" then
    if col < len(cur_line()) then set col to col + 1.
    else if row < len(lines) - 1 then
      set row to row + 1.
      set col to 0.
    end
    draw(). return.
  end
  if k == "up" then
    if row > 0 then
      set row to row - 1.
      clamp_cursor().
      draw().
    end
    return.
  end
  if k == "down" then
    if row < len(lines) - 1 then
      set row to row + 1.
      clamp_cursor().
      draw().
    end
    return.
  end
  if k == "home" then set col to 0. draw(). return. end
  if k == "end" then set col to len(cur_line()). draw(). return. end
  if k == "pageup" then
    set row to row - 15.
    clamp_cursor().
    draw().
    return.
  end
  if k == "pagedown" then
    set row to row + 15.
    clamp_cursor().
    draw().
    return.
  end

  if ctrl and k == "s" then do_save(). return. end
  if ctrl and k == "o" then do_open(). return. end
  if ctrl and k == "n" then do_new(). return. end
  if ctrl and k == "v" then
    insert_text(Conversion.expect_text(ui.clipboard(app))).
    draw().
    return.
  end
  if ctrl and k == "c" then
    let L as Text be cur_line().
    ui.set_clipboard(app, Conversion.expect_text(Strings.slice(L, 0, col))).
    return.
  end
end).

ui.on(cv, "wheel", function(ev as Map[Any, Any]) as Void
  let dy as Int be Conversion.expect_int(ev["dy"]).
  let hpx as Int be Math.floor(Conversion.expect_num(ui.get_prop(cv, "height"))).
  let total as Int be len(lines) * lineh - hpx + 40.
  if total < 0 then set total to 0. end
  set scroll to scroll - dy * lineh * 3 / 2.
  if scroll < 0 then set scroll to 0. end
  if scroll > total then set scroll to total. end
  draw().
end).

ui.on(cv, "click", function(ev as Map[Any, Any]) as Void
  let mx as Num be Conversion.expect_num(ev["x"]) -
    Conversion.expect_num(ui.get_prop(cv, "x")).
  let my as Num be Conversion.expect_num(ev["y"]) -
    Conversion.expect_num(ui.get_prop(cv, "y")) + Conversion.expect_num(scroll).
  let r as Int be Math.floor(my / Conversion.expect_num(lineh)).
  if r < 0 then set r to 0. end
  if r >= len(lines) then set r to len(lines) - 1. end
  set row to r.
  # caret column: first code point boundary past the click x
  let L as Text be cur_line().
  let n as Int be len(L).
  let c as Int be 0.
  while c < n do
    let nw as Int be ui.text_width(app, Strings.slice(L, 0, c + 1), Math.floor(fsize)).
    if Conversion.expect_num(nw) + 10.0 > mx then break. end
    set c to c + 1.
  end
  set col to c.
  ui.focus(cv).
  draw().
end).

ui.on(app, "menu", function(ev as Map[Any, Any]) as Void
  let key as Text be Conversion.expect_text(ev["key"]).
  if key == "Ctrl+N" then do_new(). end
  if key == "Ctrl+O" then do_open(). end
  if key == "Ctrl+S" then do_save(). end
  if key == "Ctrl+V" then
    insert_text(Conversion.expect_text(ui.clipboard(app))).
    draw().
  end
  if key == "Ctrl+C" then
    let L as Text be cur_line().
    ui.set_clipboard(app, Conversion.expect_text(Strings.slice(L, 0, col))).
  end
end).

ui.on(app, "resize", function(ev as Map[Any, Any]) as Void
  draw().
end).

ui.focus(cv).
# first frame so the canvas is arranged and its height is known
let e0 as List[Any] be ui.pump(app).
ui.render(app).
draw().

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
