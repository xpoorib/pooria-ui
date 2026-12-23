#!/usr/bin/env python3
"""Apply the POORIA UI native hook to a pinned POORIA language checkout.

The hook is intentionally tiny and reviewable (the same shape as the
pooria-framework integration): two edits to the stock sources.

  1. src/natives.c  — include pui.h and consult pui_native_find()
                      first inside native_find(), so the GUI natives join
                      the existing registry without touching its table.
  2. Makefile       — compile native/pui_*.c (copied to src/ by
                      tools/build.sh) and link the libraries recorded by
                      tools/deps.sh via $(PUI_NATIVE_LIBS).

Everything else lives in this repository; the language checkout stays
byte-identical to upstream apart from these two reviewable hunks.
"""
from pathlib import Path
import glob
import sys

if len(sys.argv) != 2:
    raise SystemExit("usage: patch_language.py <pooria-language-checkout>")

root = Path(sys.argv[1])
native = root / "src" / "natives.c"
makefile = root / "Makefile"

s = native.read_text()
if "pui.h" not in s:
    anchor = '#include "portable.h"'
    if anchor not in s:
        raise SystemExit("unexpected POORIA natives.c (no portable.h include); "
                         "update tools/patch_language.py")
    s = s.replace(anchor, '#include "portable.h"\n#include "pui.h"', 1)
if "pui_native_find(name)" not in s:
    old = """const NativeEntry *native_find(const char *name) {
  for (int i = 0; TABLE[i].name; i++)"""
    new = """const NativeEntry *native_find(const char *name) {
  const NativeEntry *pui = pui_native_find(name);
  if (pui) return pui;
  for (int i = 0; TABLE[i].name; i++)"""
    if old not in s:
        raise SystemExit("unexpected POORIA native_find(); "
                         "update tools/patch_language.py")
    s = s.replace(old, new, 1)
native.write_text(s)

pui_srcs = sorted(Path(p).name for p in glob.glob(str(root / "src" / "pui_*.c")))
if not pui_srcs:
    raise SystemExit("no src/pui_*.c files in the checkout; "
                     "run tools/build.sh (it copies native/ first)")

m = makefile.read_text()
if "pui_native.c" not in m:
    old = "CORE_SRC = src/common.c"
    if old not in m:
        raise SystemExit("unexpected POORIA Makefile; "
                         "update tools/patch_language.py")
    inserted = "CORE_SRC = " + " ".join("src/" + n for n in pui_srcs) + " \\\n           src/common.c"
    m = m.replace(old, inserted, 1)
if "PUI_NATIVE_LIBS" not in m:
    old = "LDFLAGS ?= -lm"
    if old not in m:
        raise SystemExit("unexpected POORIA Makefile LDFLAGS; "
                         "update tools/patch_language.py")
    m = m.replace(old, old + "\nPUI_NATIVE_LIBS ?= -lm\nLDFLAGS += $(PUI_NATIVE_LIBS)", 1)
makefile.write_text(m)
print(f"patched POORIA runtime for POORIA UI at {root} "
      f"({len(pui_srcs)} pui sources)")
