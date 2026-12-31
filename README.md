# POORIA UI

The **official GUI framework for the [POORIA](https://github.com/xpoorib/pooria-language) language** —
native application windows, a full widget set, declarative layouts,
reactive state, theming, canvas drawing, Unicode + Persian RTL, dialogs,
clipboard, accessibility and high-DPI, exposed through a clean POORIA
API.

![POORIA UI gallery](docs/images/gallery.png)

## Features

- **Native windows** — real OS windows (SDL2 renderer), resizable,
  high-DPI aware, event pump driven from POORIA.
- **Widgets** — label, button, input, checkbox, radio, slider, progress,
  separator, image, canvas, list, dropdown, table, tree, tabs, menubar,
  menu, menuitem, scroll, spacer — plus root/box containers
  (`vbox`/`hbox`).
- **Layouts** — declarative `ui.view(parent, {…})` tree building with
  grow/shrink, padding/gap, align/justify, absolute positioning, min/max
  constraints; two-pass measure/arrange engine.
- **Events + reactive state** — typed event maps (`click`, `input`,
  `change`, `select`, `key`, `menu`, `sort`, `wheel`, …) with bubbling
  `listen` handlers and `stop`; a `Store` with subscriptions, one-way
  `bind` and two-way `two_way` bindings.
- **Components** — `mount`/`unmount` scopes own their widgets, handlers
  and store subscriptions, so a component cleans up after itself. Reusable
  controls such as `scope_labeled_input` are built on top.
- **Themes** — light/dark built in, per-widget color overrides,
  `app.theme` switch at runtime.
- **Canvas drawing** — rects, lines, circles, polylines, text, images,
  clipping; PNG/BMP screenshots.
- **Unicode & RTL** — HarfBuzz shaping + FriBidi bidi, Persian text
  renders correctly, per-codepoint font fallback (incl. CJK candidates).
- **Dialogs & clipboard** — modal message dialogs, native-style file
  open/save/select dialogs, clipboard get/set.
- **Accessibility & keyboard** — focus traversal (Tab/Shift+Tab), modal
  focus scoping, menu accelerators (`Ctrl+S`…), access tree export.
- **Animations** — tween any numeric widget property with easings.

## Platform support

Priority order: **Windows → Linux → macOS**.

| Platform | Status |
| --- | --- |
| Linux | supported, CI-tested on every push (static SDL2/FreeType/HarfBuzz/FriBidi build) |
| Windows | supported, CI-tested (MSYS2 UCRT64: build + test suite green) |
| macOS | expected to work (POSIX paths); exercised via the manual "Portable CI" workflow |

No system libraries are required: `tools/deps.sh` builds pinned static
dependencies from source (SDL2, FreeType, HarfBuzz, FriBidi).

## Build from source

Requirements: `git`, `python3`, and `cmake` + `ninja` + `meson`
(`pip3 install --user cmake ninja meson` is enough), a C toolchain.

```sh
git clone https://github.com/xpoorib/pooria-ui
cd pooria-ui
bash tools/build.sh          # deps → patched language runtime → bin/por-pui
```

`bin/por-pui` is the POORIA toolchain with the UI native layer linked
in — it is a drop-in `por` (check / test / run / fmt / lint / doc /
init / install / publish / …) plus every `ui_*` native.

## Run the demos

```sh
./bin/por-pui run demos/calculator.pooria   # calculator
./bin/por-pui run demos/gallery.pooria      # every widget, themes, RTL, canvas
./bin/por-pui run demos/editor.pooria       # text editor (open/save, menus)
./bin/por-pui run demos/filemgr.pooria      # file manager
./bin/por-pui run demos/dashboard.pooria    # KPI store, sortable table, tabs
```

Headless smoke (used by CI):

```sh
SDL_VIDEODRIVER=dummy POORIA_UI_SMOKE_FRAMES=8 ./bin/por-pui run demos/gallery.pooria
```

## Use it in your app

Install the `ui` package with the POORIA package manager (registry is
this repository's `registry/` tree, served from raw.githubusercontent):

```sh
por init my-app && cd my-app
por install ui --registry https://raw.githubusercontent.com/xpoorib/pooria-ui/main/registry
```

```por
use ui.

let app be ui.app("Hello", 480, 320).
let body as Int be ui.view(app, {"kind": "vbox", "props": {"padding": 16.0, "gap": 8.0}}).
let lbl as Int be ui.view(body, {"kind": "label", "props": {"text": "Hello, POORIA UI!"}}).
let btn as Int be ui.view(body, {"kind": "button", "props": {"text": "Click me"}}).
ui.on(btn, "click", function(ev as Map[Any, Any]) as Void
  ui.set_prop(lbl, "text", "Clicked!").
end).
ui.run(app).
```

Run it with the UI-enabled runtime (`bin/por-pui run app.pooria`, or `por`
once the native layer is merged upstream).

## Limitations

Known gaps, with more detail in [docs/api.md §16](docs/api.md#16-limitations--incomplete-features):

- No platform accessibility bridge yet. `ui.access_tree` is an export for
  tests, not something screen readers can see.
- `ui.quit` stops the loop, but a window cannot be destroyed while the
  process runs. Its resources are released at process exit.
- Handler errors propagate out of `ui.run`, and the store has no per-key
  subscriptions.
- macOS is expected to work but is only exercised by the manual Portable
  CI workflow.

## Documentation

- **[docs/api.md](docs/api.md)** — full API reference: functions,
  widget kinds, properties, events, store, components, canvas ops,
  dialogs, and limitations.
- **[examples/](examples/)** — runnable component-layer example
  (`bin/por-pui run examples/components.pooria`).
- [POORIA language spec](https://github.com/xpoorib/pooria-language/blob/main/docs/language-spec.md)
- [Package format](https://github.com/xpoorib/pooria-language/blob/main/docs/package-format.md) ·
  [Registry](https://github.com/xpoorib/pooria-language/blob/main/docs/registry.md)

## Tests & CI

```sh
./bin/por-pui test          # POORIA test suite (tests/*_test.pooria)
```

GitHub Actions runs on every push/PR (`.github/workflows/ci.yml`):

1. build the toolchain from scratch (Linux),
2. run the test suite,
3. smoke-run every demo headless,
4. `por validate` the registry tree,
5. pack the package and do a local-registry `por install` + run E2E.

## Releasing

1. Bump `version` in `pooria.json` (and `src/ui.pooria` docs if needed).
2. Tag `ui-<version>` (e.g. `git tag ui-0.1.0 && git push --tags`).
3. `.github/workflows/release.yml` builds, tests, runs
   `tools/package.sh` (`por publish` → deterministic `.ppkg` +
   `.sha256` + `release.json`), creates the GitHub Release
   `ui-<version>` with those artifacts, and commits the updated
   `registry/` metadata back to `main`.

Manual path: `bash tools/package.sh` then follow
[registry.md](https://github.com/xpoorib/pooria-language/blob/main/docs/registry.md)
§ “Building a registry”.

## Repository layout

```
src/ui.pooria        public POORIA API layer (the package's main module)
native/           C sources: widgets, layout, text/shaping, draw, app, dialogs
tools/            deps.sh (pinned static deps), build.sh, package.sh, patch_language.py
demos/            calculator · gallery · editor · filemgr · dashboard
tests/            POORIA test suite (por test)
docs/             API reference + screenshots
registry/         package registry tree (index/packages/releases)
.github/          CI + release workflows
```

## How it works

The UI layer patches a pinned checkout of `pooria-language`
(`tools/patch_language.py`): native calls resolve through
`pui_native_find()` before the standard table, and `native/pui_*.c` are
compiled into the runtime. The POORIA side (`src/ui.pooria`) wraps the
natives in an idiomatic API — `ui.view` trees, `ui.on` handlers,
`ui.store`/`ui.bind` reactivity, `ui.run` event loop — so application
code never touches the native boundary.
