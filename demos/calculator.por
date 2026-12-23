# demos/calculator.por — POORIA UI calculator demo.
#
# Run:  bin/por-pui run demos/calculator.por
# Shows: declarative view trees, closure event handlers, label state.

use "../src/ui".
use Conversion.
use Collections.
use Strings.

let app be ui.app("Calculator", 320, 460).

# ---- state ---------------------------------------------------------------
let cur as Text be "0".
let acc as Num be 0.0.
let op as Text be "".
let fresh as Bool be true.
let display as Int be 0.

function show() as Void
  ui.set_prop(display, "text", cur).
end

function reset() as Void
  set cur to "0".
  set acc to 0.0.
  set op to "".
  set fresh to true.
  show().
end

function digit(d as Text) as Void
  if fresh then
    if d == "." then
      set cur to "0.".
    else
      set cur to d.
    end
    set fresh to false.
  else if d == "." and Strings.contains(cur, ".") then
    # second decimal point: ignore
  else if cur == "0" and d != "." then
    set cur to d.
  else
    set cur to cur + d.
  end
  show().
end

function negate() as Void
  if cur == "0" or cur == "Error" then
    # nothing
  else if Strings.starts_with(cur, "-") then
    set cur to Strings.slice(cur, 1, len(cur)).
  else
    set cur to "-" + cur.
  end
  show().
end

function percent() as Void
  if cur != "Error" then
    set cur to to_text(to_num(cur) / 100.0).
    set fresh to true.
    show().
  end
end

function backspace() as Void
  if cur == "Error" then
    reset().
  else if len(cur) <= 1 then
    set cur to "0".
    set fresh to true.
  else
    set cur to Strings.slice(cur, 0, len(cur) - 1).
    if cur == "-" then
      set cur to "0".
      set fresh to true.
    end
  end
  show().
end

function compute(v as Num) as Num
  if op == "+" then
    return acc + v.
  else if op == "-" then
    return acc - v.
  else if op == "×" then
    return acc * v.
  else if op == "÷" then
    if v == 0.0 then
      return 0.0.
    end
    return acc / v.
  end
  return v.
end

function apply_op(next_op as Text) as Void
  let v as Num be to_num(cur).
  if op == "" then
    set acc to v.
  else
    set acc to compute(v).
  end
  set cur to to_text(acc).
  set op to next_op.
  set fresh to true.
  show().
end

function equals() as Void
  if op == "" then
    set fresh to true.
    return.
  end
  let v as Num be to_num(cur).
  let r as Num be compute(v).
  set cur to to_text(r).
  set acc to r.
  set op to "".
  set fresh to true.
  show().
end

function press(k as Text) as Void
  if k == "C" then
    reset().
  else if k == "±" then
    negate().
  else if k == "%" then
    percent().
  else if k == "⌫" then
    backspace().
  else if k == "=" then
    equals().
  else if k == "+" or k == "-" or k == "×" or k == "÷" then
    if cur != "Error" then
      apply_op(k).
    end
  else
    digit(k).
  end
end

# ---- UI ------------------------------------------------------------------
let body be ui.view(app, {"kind": "vbox", "props": {"gap": 8, "padding": 10.0}}).

set display to ui.view(body, {"kind": "label", "props": {
  "text": "0",
  "font_size": 34.0,
  "align": "end",
  "padding": 14.0,
  "grow": 0
}}).

let rows as List[Any] be [
  ["C", "±", "%", "÷"],
  ["7", "8", "9", "×"],
  ["4", "5", "6", "-"],
  ["1", "2", "3", "+"],
  ["0", ".", "⌫", "="]
].

for r in rows do
  let row_box as Int be ui.view(body, {"kind": "hbox", "props": {"gap": 6, "grow": 1}}).
  let cells as List[Any] be Conversion.expect_list(r).
  for c in cells do
    let lbl as Text be Conversion.expect_text(c).
    let b as Int be ui.view(row_box, {"kind": "button", "props": {
      "text": lbl, "grow": 1, "font_size": 17.0, "radius": 8.0
    }}).
    ui.on(b, "click", function(ev as Map[Any, Any]) as Void
      press(lbl).
    end).
  end
end

show().
ui.run(app).
