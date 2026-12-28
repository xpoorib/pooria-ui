#!/usr/bin/env bash
# Pack the `ui` package with `por publish`.
#
# The repository root also holds toolchain sources (native/, tools/,
# tests/, demos/, bin/) that must not ship inside the .ppkg, and
# `por publish` packs everything except its fixed exclusion list — so we
# publish from a lean staging tree containing only the package's
# POORIA surface.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
POR="${POR:-$ROOT/bin/por-pui}"
STAGE="$ROOT/.pkgstage"

if [[ ! -x "$POR" ]]; then
  echo "package.sh: $POR not found — run 'bash tools/build.sh' first" >&2
  exit 1
fi

rm -rf "$STAGE"
mkdir -p "$STAGE/src"
cp "$ROOT/pooria.json" "$STAGE/"
cp "$ROOT/src/ui.pooria" "$STAGE/src/"
cp "$ROOT/README.md" "$STAGE/"
if [[ -d "$ROOT/docs" ]]; then
  cp -r "$ROOT/docs" "$STAGE/docs"
fi

(cd "$STAGE" && "$POR" publish)

mkdir -p "$ROOT/dist"
cp "$STAGE/dist/"* "$ROOT/dist/"
rm -rf "$STAGE"

echo "package.sh: artifacts in dist/"
ls -la "$ROOT/dist/"
