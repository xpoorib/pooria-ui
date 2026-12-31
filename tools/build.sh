#!/usr/bin/env bash
# tools/build.sh — build the POORIA UI toolchain binary `bin/por-pui`.
#
#   1. tools/deps.sh        builds the pinned native libraries (SDL2,
#                          FreeType, HarfBuzz, FriBidi) into .deps/prefix
#                          (skipped when already stamped).
#   2. clone/pin           xpoorib/pooria-language at POORIA_LANGUAGE_REF
#                          into .build/pooria-language (gitignored).
#   3. copy                native/*.c, native/*.h, native/pui_vendor/* into
#                          the checkout's src/.
#   4. patch               tools/patch_language.py (two hunks: native_find
#                          hook + Makefile sources/libs).
#   5. make                builds the stock CLI with the GUI natives
#                          linked in; the binary is installed as
#                          bin/por-pui (bin/por-pui.exe on Windows).
#
# Usage:  tools/build.sh          (env overrides below)
#   POORIA_LANGUAGE_REF=<sha>     pin the language revision (default: main)
#   JOBS=<n>                      parallel compile jobs
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export PATH="$HOME/.local/bin:$PATH"

LANGUAGE_REF="${POORIA_LANGUAGE_REF:-c346c1c121d65733a61b16bea3baedefc8c06f7f}"
LANGUAGE_REPO="${POORIA_LANGUAGE_REPO:-https://github.com/xpoorib/pooria-language.git}"
BUILD_DIR="$ROOT/.build/pooria-language"
JOBS="${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}"

log() { printf '[build] %s\n' "$*"; }
die() { printf '[build] ERROR: %s\n' "$*" >&2; exit 1; }

# ---- 1. native dependencies ---------------------------------------------
"$ROOT/tools/deps.sh"
PUI_PREFIX="$ROOT/.deps/prefix"
# shellcheck source=/dev/null
source "$PUI_PREFIX/pui-link-flags.sh"
log "deps: $PUI_PREFIX"

# ---- 2. pinned language checkout ----------------------------------------
if [[ ! -d "$BUILD_DIR/.git" ]]; then
  log "cloning pooria-language @ $LANGUAGE_REF"
  mkdir -p "$(dirname "$BUILD_DIR")"
  git clone --quiet "$LANGUAGE_REPO" "$BUILD_DIR"
fi
git -C "$BUILD_DIR" fetch --quiet origin "$LANGUAGE_REF" 2>/dev/null || true
git -C "$BUILD_DIR" checkout --quiet --detach "$LANGUAGE_REF"
git -C "$BUILD_DIR" reset --hard --quiet "$LANGUAGE_REF"
[[ "$(git -C "$BUILD_DIR" rev-parse HEAD)" == "$LANGUAGE_REF" ]] \
  || die "language checkout is not at $LANGUAGE_REF"
log "language: $(git -C "$BUILD_DIR" rev-parse --short HEAD)"

# ---- 3. copy the UI natives into the checkout ----------------------------
rm -f "$BUILD_DIR"/src/pui_*.c "$BUILD_DIR"/src/pui_*.h
cp "$ROOT"/native/*.c "$ROOT"/native/*.h "$BUILD_DIR/src/"
if [[ -d "$ROOT/native/pui_vendor" ]]; then
  mkdir -p "$BUILD_DIR/src/pui_vendor"
  cp -r "$ROOT/native/pui_vendor/." "$BUILD_DIR/src/pui_vendor/"
fi

# ---- 4. patch + build ----------------------------------------------------
python3 "$ROOT/tools/patch_language.py" "$BUILD_DIR"

# Match the stock CFLAGS exactly, then add our include paths.
PUI_CFLAGS="-std=c11 -Wall -Wextra -O2 -g -Isrc ${PUI_DES_INCLUDES}"
# SDL_MAIN_HANDLED: we keep our own main() (the stock CLI's), SDL must not
# rewrite it into SDL_main on Windows/macOS.
PUI_CFLAGS="$PUI_CFLAGS -DSDL_MAIN_HANDLED"

log "compiling por-pui (JOBS=$JOBS)"
make -C "$BUILD_DIR" clean >/dev/null
make -C "$BUILD_DIR" -j"$JOBS" por \
  CFLAGS="$PUI_CFLAGS" \
  PUI_NATIVE_LIBS="$PUI_DES_LIBS" \
  >/dev/null

# ---- 5. install ----------------------------------------------------------
mkdir -p "$ROOT/bin"
SRC_BIN="$BUILD_DIR/por"
if [[ -f "$SRC_BIN.exe" ]]; then SRC_BIN="$SRC_BIN.exe"; fi
EXE=""
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) EXE=".exe" ;;
esac
TMP="$ROOT/bin/.pooria-pui.new.$$"
cp "$SRC_BIN" "$TMP"
chmod +x "$TMP"
mv -f "$TMP" "$ROOT/bin/por-pui$EXE"
"$ROOT/bin/por-pui$EXE" version
log "built bin/por-pui$EXE"
