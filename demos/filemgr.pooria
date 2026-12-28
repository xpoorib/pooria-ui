# demos/filemgr.por — a small file manager built on POORIA UI.
# Navigation, path bar, new folder, open-file info dialog, keyboard.

use "../src/ui".
use Conversion.
use Collections.
use Strings.
use Math.
use Files.

let app be ui.app("Files — POORIA UI", 720, 500).

let cur as Text be Files.cwd().
let entries as List[Any] be [].

let path_input as Int be 0.
let list_w as Int be 0.
let status as Int be 0.

function fmt_size(n as Int) as Text
  if n < 1024 then return to_text(n) + " B". end
  let k as Num be Conversion.expect_num(n) / 1024.0.
  if n < 1024 * 1024 then return Strings.slice(to_text(k), 0, 4) + " KB". end
  let m as Num be k / 1024.0.
  return Strings.slice(to_text(m), 0, 4) + " MB".
end

function parent_of(p as Text) as Text
  let norm as Text be Files.normalize(p).
  let last as Int be -1.
  let scan as Int be 0.
  while scan < len(norm) do
    if Strings.slice(norm, scan, scan + 1) == "/" then set last to scan. end
    set scan to scan + 1.
  end
  if last <= 0 then return "/". end
  return Strings.slice(norm, 0, last).
end

function refresh() as Void
  let names be Files.list(cur).
  set entries to [].
  let dirs as List[Any] be [].
  let files as List[Any] be [].
  let i as Int be 0.
  while i < len(names) do
    let nm as Text be Conversion.expect_text(names[i]).
    let full as Text be Files.join(cur, nm).
    if Files.is_dir(full) then
      Collections.push(dirs, {"name": nm + "/", "dir": true, "path": full}).
    else
      Collections.push(files, {"name": nm, "dir": false, "path": full}).
    end
    set i to i + 1.
  end
  let j as Int be 0.
  while j < len(dirs) do
    Collections.push(entries, dirs[j]).
    set j to j + 1.
  end
  set j to 0.
  while j < len(files) do
    Collections.push(entries, files[j]).
    set j to j + 1.
  end

  let items as List[Any] be [].
  set j to 0.
  while j < len(entries) do
    let e be entries[j].
    Collections.push(items, Conversion.expect_text(e["name"])).
    set j to j + 1.
  end
  ui.set_prop(list_w, "items", items).
  ui.set_prop(path_input, "text", cur).
  ui.set_prop(status, "text",
    to_text(len(dirs)) + " folders, " + to_text(len(files)) + " files — " + cur).
end

function navigate(p as Text) as Void
  let target as Text be p.
  if len(target) == 0 then return. end
  if not Files.is_dir(target) then
    ui.message(app, "Not a directory", target, ["OK"]).
    return.
  end
  set cur to Files.normalize(target).
  refresh().
  ui.set_prop(list_w, "selected", -1).
end

function selected_entry() as Map[Any, Any]
  let idx as Int be Conversion.expect_int(ui.get_prop(list_w, "selected")).
  if idx < 0 or idx >= len(entries) then
    raise "no selection".
  end
  return Conversion.expect_map(entries[idx]).
end

function activate() as Void
  let e be selected_entry().
  let p as Text be Conversion.expect_text(e["path"]).
  let isdir as Bool be Conversion.expect_bool(e["dir"]).
  if isdir then
    navigate(p).
  else
    let sz as Int be Files.size(p).
    let mt as Num be Files.mtime(p).
    ui.message(app, Conversion.expect_text(e["name"]),
      "Size: " + fmt_size(sz) + "\nModified: " + to_text(mt), ["OK"]).
  end
end

function go_up() as Void
  navigate(parent_of(cur)).
end

function new_folder() as Void
  let base as Text be Files.join(cur, "New folder").
  let candidate as Text be base.
  let n as Int be 2.
  while Files.is_dir(candidate) or Files.is_file(candidate) do
    set candidate to base + " " + to_text(n).
    set n to n + 1.
  end
  Files.mkdir(candidate).
  refresh().
end

# ---- UI -------------------------------------------------------------------

let menubar as Int be ui.view(app, {"kind": "menubar", "children": [
  {"kind": "menu", "props": {"text": "File"}, "children": [
    {"kind": "menuitem", "props": {"title": "New Folder", "accel": "F2"}},
    {"kind": "menuitem", "props": {"title": "Refresh", "accel": "F5"}},
    {"kind": "menuitem", "props": {"title": "Quit", "accel": "Ctrl+Q"}}
  ]}
]}).

let body as Int be ui.view(app, {"kind": "vbox", "props": {"grow": 1, "gap": 6.0}}).

let bar as Int be ui.view(body, {"kind": "hbox", "props": {"gap": 6.0, "height": 32.0}}).
set path_input to ui.view(bar, {"kind": "input", "props": {"grow": 1, "placeholder": "Path…"}}).
let go_btn as Int be ui.view(bar, {"kind": "button", "props": {"text": "Go"}}).
let up_btn as Int be ui.view(bar, {"kind": "button", "props": {"text": "Up"}}).
let mk_btn as Int be ui.view(bar, {"kind": "button", "props": {"text": "New Folder"}}).

set list_w to ui.view(body, {"kind": "list", "props": {"grow": 1, "focusable": true}}).
set status to ui.view(body, {"kind": "label", "props": {
  "height": 24.0, "font_size": 12.0, "text": ""}}).

# ---- events ---------------------------------------------------------------

ui.on(go_btn, "click", function(ev as Map[Any, Any]) as Void
  navigate(Conversion.expect_text(ui.get_prop(path_input, "text"))).
end).

ui.on(up_btn, "click", function(ev as Map[Any, Any]) as Void
  go_up().
end).

ui.on(mk_btn, "click", function(ev as Map[Any, Any]) as Void
  new_folder().
end).

ui.on(list_w, "dblclick", function(ev as Map[Any, Any]) as Void
  activate().
end).

ui.on(list_w, "key", function(ev as Map[Any, Any]) as Void
  let k as Text be Conversion.expect_text(ev["key"]).
  let down as Bool be Conversion.expect_bool(ev["down"]).
  if not down then return. end
  if k == "enter" then activate(). end
  if k == "backspace" then go_up(). end
end).

ui.on(app, "menu", function(ev as Map[Any, Any]) as Void
  let key as Text be Conversion.expect_text(ev["key"]).
  if key == "F2" then new_folder(). end
  if key == "F5" then refresh(). end
  if key == "Ctrl+Q" then ui.quit(app). end
end).

# initial view
navigate(cur).

let shot as Text be Files.env("POORIA_UI_SHOT").
if len(shot) > 0 then
  for i from 0 to 4 do
    let evs as List[Any] be ui.pump(app).
    ui.render(app).
  end
  ui.screenshot(app, shot).
end

ui.run(app).
