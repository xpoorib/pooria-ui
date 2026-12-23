#!/usr/bin/env bash
# tools/deps.sh — build POORIA UI's pinned native dependencies into .deps/prefix.
#
# The framework links four proven open-source libraries, all built from
# pinned upstream git tags so every platform gets the same versions:
#
#   SDL2      windowing, input events, rendering, clipboard, timers
#   FreeType  font loading and glyph rasterization
#   HarfBuzz  complex text shaping (Arabic/Persian joining, kerning, ligatures)
#   FriBidi   Unicode Bidirectional Algorithm (Persian/Hebrew RTL layout)
#
# Usage:
#   tools/deps.sh                 # build everything (skipped when stamped)
#   PUI_FORCE_DEPS=1 tools/deps.sh   # rebuild from scratch
#
# Requirements: git, a C11/C++17 compiler, make, python3, plus
#   cmake + ninja (SDL2, FreeType) and meson + ninja (FriBidi, HarfBuzz).
#   `pip3 install cmake ninja meson` is enough on any platform.
#
# Platform notes:
#   Linux   X11 development headers are picked up automatically when
#           present (libx11-dev libxext-dev libxcursor-dev libxi-dev
#           libxfixes-dev libxrandr-dev libxss-dev); without them SDL2
#           builds with the headless "dummy" driver (tests only).
#   Windows MSYS2 UCRT64: pacman -S git make python3 mingw-w64-ucrt-x86_64-gcc
#           mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
#           mingw-w64-ucrt-x86_64-meson
#   macOS   Xcode command line tools; brew install cmake ninja meson
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEPS="$ROOT/.deps"
SRC="$DEPS/src"
PREFIX="$DEPS/prefix"
JOBS="${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}"

# Pinned upstream tags — bump deliberately, then delete .deps/prefix.
SDL_TAG="${PUI_SDL_TAG:-release-2.32.10}"
FT_TAG="${PUI_FT_TAG:-VER-2-13-3}"
HB_TAG="${PUI_HB_TAG:-15.2.0}"
FB_TAG="${PUI_FB_TAG:-v1.0.18}"

OS="$(uname -s)"
case "$OS" in
  MINGW*|MSYS*|CYGWIN*) HOST=windows ;;
  Darwin)               HOST=macos ;;
  *)                    HOST=linux ;;
esac

export PATH="$HOME/.local/bin:$PATH"

log() { printf '[deps] %s\n' "$*"; }
die() { printf '[deps] ERROR: %s\n' "$*" >&2; exit 1; }

need() { command -v "$1" >/dev/null 2>&1 || die "'$1' is required (pip3 install cmake ninja meson / apt / brew / pacman)"; }

STAMP="$PREFIX/.stamp-${SDL_TAG}-${FT_TAG}-${HB_TAG}-${FB_TAG}-${HOST}"
if [[ -f "$STAMP" && "${PUI_FORCE_DEPS:-0}" != "1" ]]; then
  log "already built ($STAMP); set PUI_FORCE_DEPS=1 to rebuild"
  exit 0
fi

# toolchain is only needed when we actually have to (re)build
need git; need python3; need cmake; need ninja; need meson

mkdir -p "$SRC" "$PREFIX"

fetch() { # fetch <name> <url> <tag>
  local name="$1" url="$2" tag="$3"
  local dir="$SRC/$name"
  if [[ ! -d "$dir/.git" ]]; then
    log "cloning $name ($tag)"
    git clone --quiet --depth 1 --branch "$tag" "$url" "$dir" \
      || die "failed to clone $url @$tag"
    return
  fi
  local cur; cur="$(git -C "$dir" describe --tags --exact-match 2>/dev/null || true)"
  if [[ "$cur" != "$tag" ]]; then
    log "updating $name to $tag"
    rm -rf "$dir"
    git clone --quiet --depth 1 --branch "$tag" "$url" "$dir" \
      || die "failed to clone $url @$tag"
  fi
}

# ---------------------------------------------------------------- SDL2 -----
fetch SDL https://github.com/libsdl-org/SDL.git "$SDL_TAG"
log "building SDL2 ($SDL_TAG)"
cmake -S "$SRC/SDL" -B "$DEPS/build-sdl" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DSDL_STATIC=ON -DSDL_SHARED=OFF \
  -DSDL_TEST=OFF -DSDL_TESTS=OFF \
  -DSDL_AUDIO=OFF -DSDL_JOYSTICK=OFF -DSDL_HAPTIC=OFF \
  -DSDL_HIDAPI=OFF -DSDL_POWER=OFF -DSDL_SENSOR=OFF \
  -DSDL_EXAMPLES=OFF \
  >/dev/null
ninja -C "$DEPS/build-sdl" install >/dev/null
log "SDL2 installed"

# ------------------------------------------------------------- FreeType -----
fetch freetype https://github.com/freetype/freetype.git "$FT_TAG"
log "building FreeType ($FT_TAG)"
cmake -S "$SRC/freetype" -B "$DEPS/build-ft" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON \
  -DFT_DISABLE_ZLIB=TRUE -DFT_DISABLE_BZIP2=TRUE \
  -DFT_DISABLE_PNG=TRUE -DFT_DISABLE_HARFBUZZ=TRUE \
  -DFT_DISABLE_BROTLI=TRUE \
  -DFT_DISABLE_UNHINTED=FALSE \
  >/dev/null
ninja -C "$DEPS/build-ft" install >/dev/null
log "FreeType installed"

# --------------------------------------------------------------- FriBidi -----
fetch fribidi https://github.com/fribidi/fribidi.git "$FB_TAG"
log "building FriBidi ($FB_TAG)"
FB_LOG="$DEPS/meson-fb.log"
meson setup "$DEPS/build-fb" "$SRC/fribidi" \
  --prefix="$PREFIX" --libdir=lib --buildtype=release \
  --default-library=static -Ddocs=false -Dtests=false >"$FB_LOG" 2>&1 \
  || { log "FriBidi: first meson setup failed, retrying --wipe";
       meson setup --wipe "$DEPS/build-fb" "$SRC/fribidi" \
       --prefix="$PREFIX" --libdir=lib --buildtype=release \
       --default-library=static -Ddocs=false -Dtests=false >>"$FB_LOG" 2>&1; } \
  || { cat "$FB_LOG" >&2; die "FriBidi meson setup failed"; }
meson compile -C "$DEPS/build-fb" >>"$FB_LOG" 2>&1 \
  || { cat "$FB_LOG" >&2; die "FriBidi build failed"; }
meson install -C "$DEPS/build-fb" >>"$FB_LOG" 2>&1 \
  || { cat "$FB_LOG" >&2; die "FriBidi install failed"; }
log "FriBidi installed"

# -------------------------------------------------------------- HarfBuzz -----
fetch harfbuzz https://github.com/harfbuzz/harfbuzz.git "$HB_TAG"
log "building HarfBuzz ($HB_TAG)"
HB_LOG="$DEPS/meson-hb.log"
HB_OPTS="--prefix=$PREFIX --libdir=lib --buildtype=release
  --default-library=static
  -Dtests=disabled -Ddocs=disabled -Dintrospection=disabled
  -Dutilities=disabled -Dbenchmark=disabled
  -Dglib=disabled -Dgobject=disabled -Dcairo=disabled
  -Dfreetype=disabled -Dpng=disabled -Dzlib=disabled
  -Dicu=disabled -Dgraphite2=disabled
  -Draster=disabled -Dvector=disabled -Dgpu=disabled"
# shellcheck disable=SC2086
meson setup "$DEPS/build-hb" "$SRC/harfbuzz" $HB_OPTS >"$HB_LOG" 2>&1 \
  || { log "HarfBuzz: first meson setup failed, retrying --wipe";
       # shellcheck disable=SC2086
       meson setup --wipe "$DEPS/build-hb" "$SRC/harfbuzz" $HB_OPTS >>"$HB_LOG" 2>&1; } \
  || { cat "$HB_LOG" >&2; die "HarfBuzz meson setup failed"; }
meson compile -C "$DEPS/build-hb" >>"$HB_LOG" 2>&1 \
  || { cat "$HB_LOG" >&2; die "HarfBuzz build failed"; }
meson install -C "$DEPS/build-hb" >>"$HB_LOG" 2>&1 \
  || { cat "$HB_LOG" >&2; die "HarfBuzz install failed"; }
log "HarfBuzz installed"

# ---------------------------------------------------- platform link flags ---
# Written next to the libraries; tools/build.sh sources this file.
LINKFLAGS_FILE="$PREFIX/pui-link-flags.sh"
{
  echo "# generated by tools/deps.sh for $HOST"
  echo "PUI_DES_LIBS=\"-L\$PUI_PREFIX/lib -lSDL2 -lfreetype -lharfbuzz -lfribidi\""
  echo "PUI_DES_INCLUDES=\"-I\$PUI_PREFIX/include -I\$PUI_PREFIX/include/SDL2 -I\$PUI_PREFIX/include/freetype2 -I\$PUI_PREFIX/include/harfbuzz -I\$PUI_PREFIX/include/fribidi\""
  case "$HOST" in
    linux)
      X11_LIBS=""
      # Mirror SDL2's own X11 probing: only link what the headers promise.
      header_has() { [[ -f "/usr/include/$1" ]] || [[ -f "/usr/local/include/$1" ]]; }
      header_has X11/Xlib.h      && X11_LIBS="$X11_LIBS -lX11"
      header_has X11/extensions/Xext.h && X11_LIBS="$X11_LIBS -lXext"
      header_has X11/Xcursor/Xcursor.h && X11_LIBS="$X11_LIBS -lXcursor"
      header_has X11/extensions/XInput.h && X11_LIBS="$X11_LIBS -lXi"
      header_has X11/extensions/Xfixes.h && X11_LIBS="$X11_LIBS -lXfixes"
      header_has X11/extensions/Xrandr.h && X11_LIBS="$X11_LIBS -lXrandr"
      header_has X11/extensions/scrnsaver.h && X11_LIBS="$X11_LIBS -lXss"
      echo "PUI_DES_LIBS=\"\$PUI_DES_LIBS$X11_LIBS -lstdc++ -lm -lpthread -ldl\""
      ;;
    macos)
      echo "PUI_DES_LIBS=\"\$PUI_DES_LIBS -framework Cocoa -framework IOKit -framework CoreVideo -framework CoreFoundation -framework QuartzCore -framework ApplicationServices -framework Carbon -framework ForceFeedback -framework GameController -framework Security -framework libc++\""
      ;;
    windows)
      echo "PUI_DES_LIBS=\"\$PUI_DES_LIBS -mconsole -lgdi32 -luser32 -lwinmm -limm32 -lole32 -loleaut32 -lversion -lsetupapi -lhid -lcfgmgr32 -lshell32 -ladvapi32 -lshlwapi -luuid -lwindowscodecs -lwinpthread\""
      ;;
  esac
} > "$LINKFLAGS_FILE"
log "wrote $LINKFLAGS_FILE"

rm -f "$PREFIX/.stamp-"*-* 2>/dev/null || true
touch "$STAMP"
log "done: $PREFIX"
