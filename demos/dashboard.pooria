# demos/dashboard.por — an analytics dashboard built on POORIA UI.
# KPI cards bound to a reactive store, sortable table, tabs, animated
# progress, theme toggle, menubar + status.

use "../src/ui".
use Conversion.
use Collections.
use Strings.
use Math.
use Files.
use Time.

let app be ui.app("Dashboard — POORIA UI", 860, 580).

# ---- reactive store -------------------------------------------------------

let st be ui.store().
ui.store_set(st, "revenue", "$128.4k").
ui.store_set(st, "orders", "1,842").
ui.store_set(st, "visitors", "23.7k").
ui.store_set(st, "conv", "4.6%").
ui.store_set(st, "target", 62.0).

# ---- sample data ----------------------------------------------------------

let table_rows as List[Any] be [
  ["North", "42,101", "$38.2k", "+12%"],
  ["South", "31,877", "$29.9k", "+4%"],
  ["East", "58,420", "$41.1k", "+19%"],
  ["West", "27,336", "$19.2k", "-3%"]
].

let sort_col as Int be 0.
let sort_asc as Bool be true.
let tbl as Int be 0.

function sorted_rows() as List[Any]
  let out as List[Any] be [].
  let i as Int be 0.
  while i < len(table_rows) do
    Collections.push(out, table_rows[i]).
    set i to i + 1.
  end
  # insertion sort on the sort_col text
  let a as Int be 1.
  while a < len(out) do
    let key be out[a].
    let keytxt as Text be Conversion.expect_text(
      Conversion.expect_list(key)[sort_col]).
    let b as Int be a - 1.
    while b >= 0 do
      let btxt as Text be Conversion.expect_text(
        Conversion.expect_list(out[b])[sort_col]).
      let better as Bool be false.
      if sort_asc then
        set better to btxt > keytxt.
      else
        set better to btxt < keytxt.
      end
      if not better then break. end
      set out[b + 1] to out[b].
      set b to b - 1.
    end
    set out[b + 1] to key.
    set a to a + 1.
  end
  return out.
end

function push_table() as Void
  ui.set_prop(tbl, "rows", sorted_rows()).
end

# ---- layout ---------------------------------------------------------------

let menubar as Int be ui.view(app, {"kind": "menubar", "children": [
  {"kind": "menu", "props": {"text": "Dashboard"}, "children": [
    {"kind": "menuitem", "props": {"title": "Refresh", "accel": "F5"}},
    {"kind": "menuitem", "props": {"title": "Toggle Theme", "accel": "Ctrl+T"}},
    {"kind": "menuitem", "props": {"title": "Quit", "accel": "Ctrl+Q"}}
  ]}
]}).

let body as Int be ui.view(app, {"kind": "vbox", "props": {
  "grow": 1, "padding": 12.0, "gap": 10.0}}).

# KPI cards
let cards as Int be ui.view(body, {"kind": "hbox", "props": {"gap": 10.0, "height": 84.0}}).

function card(caption as Text, key as Text) as Int
  let c as Int be ui.view(cards, {"kind": "vbox", "props": {
    "grow": 1, "padding": 10.0, "gap": 4.0, "radius": 8.0, "border_width": 1.0}}).
  let v as Int be ui.view(c, {"kind": "label", "props": {
    "bold": true, "font_size": 22.0, "text": "—"}}).
  let cap as Int be ui.view(c, {"kind": "label", "props": {
    "font_size": 12.0, "text": caption}}).
  ui.bind(v, st, key, "text").
  return c.
end

let c1 be card("Revenue", "revenue").
let c2 be card("Orders", "orders").
let c3 be card("Visitors", "visitors").
let c4 be card("Conversion", "conv").

# tabs: table view + list/tree view
let tabs as Int be ui.view(body, {"kind": "tabs", "props": {"grow": 1}}).

let tab_table as Int be ui.view(tabs, {"kind": "tab", "props": {"text": "Regions"}}).
set tbl to ui.view(tab_table, {"kind": "table", "props": {
  "grow": 1, "focusable": true,
  "columns": ["Region", "Users", "Revenue", "Trend"],
  "rows": []}}).

let tab_mix as Int be ui.view(tabs, {"kind": "tab", "props": {"text": "Segments"}}).
let mix as Int be ui.view(tab_mix, {"kind": "hbox", "props": {"grow": 1, "gap": 10.0}}).
let seg_list as Int be ui.view(mix, {"kind": "list", "props": {
  "grow": 1, "items": ["Enterprise", "SMB", "Consumer", "Education"]}}).
let seg_tree as Int be ui.view(mix, {"kind": "tree", "props": {
  "grow": 1,
  "items": [
    {"text": "Paid", "children": [
      {"text": "Search"},
      {"text": "Social"}
    ]},
    {"text": "Organic", "children": [
      {"text": "Direct"},
      {"text": "Referral"}
    ]}
  ]}}).

# progress + slider bound to target
let prog_row as Int be ui.view(body, {"kind": "hbox", "props": {"gap": 10.0, "height": 28.0}}).
let prog as Int be ui.view(prog_row, {"kind": "progress", "props": {"grow": 1, "value": 62.0}}).
let slider as Int be ui.view(prog_row, {"kind": "slider", "props": {
  "width": 180.0, "value": 62.0, "min": 0.0, "max": 100.0, "focusable": true}}).

let status as Int be ui.view(body, {"kind": "label", "props": {
  "height": 22.0, "font_size": 12.0, "text": "Ready."}}).

# initial table data
push_table().

# ---- events ---------------------------------------------------------------

ui.on(tbl, "sort", function(ev as Map[Any, Any]) as Void
  let idx as Int be Conversion.expect_int(ev["col"]).
  if idx == sort_col then
    set sort_asc to not sort_asc.
  else
    set sort_col to idx.
    set sort_asc to true.
  end
  push_table().
  let dir as Text be "descending".
  if sort_asc then set dir to "ascending". end
  ui.set_prop(status, "text",
    "Sorted by column " + to_text(idx + 1) + " (" + dir + ")").
end).

ui.on(slider, "change", function(ev as Map[Any, Any]) as Void
  let v as Num be Conversion.expect_num(ev["value"]).
  ui.set_prop(prog, "value", v).
  ui.store_set(st, "target", v).
  ui.set_prop(status, "text", "Target set to " + to_text(Math.round(v)) + "%").
end).

ui.on(slider, "input", function(ev as Map[Any, Any]) as Void
  let v as Num be Conversion.expect_num(ev["value"]).
  ui.set_prop(prog, "value", v).
end).

function refresh_kpis() as Void
  # nudge numbers so the store visibly updates
  let tick as Int be Time.now_ms() % 1000.
  let base as Num be 128.4 + Conversion.expect_num(tick % 7).
  ui.store_set(st, "revenue", "$" + Strings.slice(to_text(base), 0, 5) + "k").
  ui.store_set(st, "orders", to_text(1842 + (tick % 50))).
  let tgt as Num be Conversion.expect_num(ui.get_prop(prog, "value")).
  ui.set_prop(prog, "value", (tgt + 6.0) % 100.0).
end

ui.on(app, "menu", function(ev as Map[Any, Any]) as Void
  let key as Text be Conversion.expect_text(ev["key"]).
  if key == "Ctrl+Q" then ui.quit(app). end
  if key == "F5" then refresh_kpis(). end
  if key == "Ctrl+T" then
    let theme as Text be Conversion.expect_text(ui.get_prop(app, "theme")).
    if theme == "dark" then
      ui.set_prop(app, "theme", "light").
    else
      ui.set_prop(app, "theme", "dark").
    end
    ui.set_prop(status, "text", "Theme: " +
      Conversion.expect_text(ui.get_prop(app, "theme"))).
  end
end).

ui.on(tbl, "key", function(ev as Map[Any, Any]) as Void
  let k as Text be Conversion.expect_text(ev["key"]).
  let down as Bool be Conversion.expect_bool(ev["down"]).
  if down and k == "f5" then refresh_kpis(). end
end).

# ---- screenshot / run -----------------------------------------------------

let shot as Text be Files.env("POORIA_UI_SHOT").
if len(shot) > 0 then
  for i from 0 to 9 do
    let evs as List[Any] be ui.pump(app).
    ui.render(app).
  end
  ui.screenshot(app, shot).
end

ui.run(app).
