use "../src/ui".
use Conversion.
use Collections.
let app be ui.app("dbg2", 300, 200).
let box be ui.view(app, {"kind": "vbox"}).
let got be 0.
let want as Text be "".
for i from 0 to 2 do
  let kk as Text be to_text(i).
  let b be ui.view(box, {"kind": "button", "props": {"text": kk}}).
  ui.on(b, "click", function(ev as Map[Any, Any]) as Void
    set got to got + 1.
    set want to kk.
  end).
end
# buttons: ids? find via access tree order — dispatch to the 2nd button
let at be ui.access_tree(app).
function nth_button(nodes as List[Any], n as Int) as Int
  let c be 0.
  for x in nodes do
    let m as Map[Any, Any] be Conversion.expect_map(x).
    if Conversion.expect_text(m["role"]) == "button" then
      if c == n then
        return Conversion.expect_int(m["id"]).
      end
      set c to c + 1.
    end
    if Collections.has(m, "children") then
      let f as Int be nth_button(Conversion.expect_list(m["children"]), n).
      if f > 0 then
        return f.
      end
    end
  end
  return 0.
end
let b2 as Int be nth_button(at, 1).
ui.dispatch({"type": "click", "widget": b2}).
print("got=" + to_text(got) + " want=" + want).
assert(got == 1 and want == "1", "closure per iteration captured correctly").
ui.quit(app).
print("closure ok").
