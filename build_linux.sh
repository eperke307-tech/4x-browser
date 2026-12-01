#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-4xBrowser}"

if [ ! -f "$ROOT/src/adblock_data.h" ]; then
  python3 "$ROOT/tools/gen_adblock.py"
fi

if pkg-config --exists webkit2gtk-4.1; then
  WK_PKG="webkit2gtk-4.1"
elif pkg-config --exists webkit2gtk-4.0; then
  WK_PKG="webkit2gtk-4.0"
else
  echo "Error: webkit2gtk-4.1 or webkit2gtk-4.0 development package not found." >&2
  exit 1
fi

CFLAGS="-Os -fstack-protector-strong -Wall -Wextra -Werror -ffunction-sections -I$ROOT/src $(pkg-config --cflags gtk+-3.0 $WK_PKG libcurl libcrypto)"
LIBS="-Wl,--gc-sections $(pkg-config --libs gtk+-3.0 $WK_PKG libcurl libcrypto) -lpthread"

gcc $CFLAGS \
  "$ROOT/src/ui_linux.c" \
  "$ROOT/src/tab.c" \
  "$ROOT/src/adblock.c" \
  "$ROOT/src/html.c" \
  "$ROOT/src/net.c" \
  "$ROOT/src/vault.c" \
  -s -o "$ROOT/$OUT" $LIBS

SZ=$(stat -c%s "$ROOT/$OUT")
echo "Built $OUT: $SZ bytes"
