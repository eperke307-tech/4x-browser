#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
APP="$ROOT/4xBrowser.app"
CONTENTS="$APP/Contents"
MACOS_DIR="$CONTENTS/MacOS"
RES_DIR="$CONTENTS/Resources"

if [ ! -f "$ROOT/src/adblock_data.h" ]; then
  python3 "$ROOT/tools/gen_adblock.py"
fi
if [ ! -f "$ROOT/assets/4x_logo.icns" ]; then
  python3 "$ROOT/tools/gen_icon.py"
fi

OPENSSL_PREFIX="$(brew --prefix openssl@3 2>/dev/null || echo /opt/homebrew/opt/openssl@3)"
if [ ! -d "$OPENSSL_PREFIX/include" ]; then
  OPENSSL_PREFIX="/usr/local/opt/openssl@3"
fi

rm -rf "$APP"
mkdir -p "$MACOS_DIR" "$RES_DIR"

CFLAGS_COMMON="-Os -Wall -Wextra -Werror -I$ROOT/src -I$OPENSSL_PREFIX/include"
OBJ_DIR="$ROOT/build_obj_mac"
mkdir -p "$OBJ_DIR"

clang $CFLAGS_COMMON -c "$ROOT/src/tab.c"     -o "$OBJ_DIR/tab.o"
clang $CFLAGS_COMMON -c "$ROOT/src/adblock.c" -o "$OBJ_DIR/adblock.o"
clang $CFLAGS_COMMON -c "$ROOT/src/html.c"    -o "$OBJ_DIR/html.o"
clang $CFLAGS_COMMON -c "$ROOT/src/net.c"     -o "$OBJ_DIR/net.o"
clang $CFLAGS_COMMON -c "$ROOT/src/vault.c"   -o "$OBJ_DIR/vault.o"
clang $CFLAGS_COMMON -fobjc-arc -c "$ROOT/src/ui_macos.m" -o "$OBJ_DIR/ui_macos.o"

clang -fobjc-arc -dead_strip \
  "$OBJ_DIR/ui_macos.o" "$OBJ_DIR/tab.o" "$OBJ_DIR/adblock.o" "$OBJ_DIR/html.o" "$OBJ_DIR/net.o" "$OBJ_DIR/vault.o" \
  -o "$MACOS_DIR/4xBrowser" \
  -L"$OPENSSL_PREFIX/lib" -lcrypto -lcurl -lpthread \
  -framework Cocoa -framework WebKit

strip -x "$MACOS_DIR/4xBrowser" || true
rm -rf "$OBJ_DIR"

cp "$ROOT/assets/4x_logo.icns" "$RES_DIR/4x_logo.icns"
cat > "$CONTENTS/Info.plist" << 'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleExecutable</key>
  <string>4xBrowser</string>
  <key>CFBundleIdentifier</key>
  <string>com.4xbrowser.app</string>
  <key>CFBundleName</key>
  <string>4x Browser</string>
  <key>CFBundleDisplayName</key>
  <string>4x Browser</string>
  <key>CFBundleVersion</key>
  <string>3.0.0</string>
  <key>CFBundleShortVersionString</key>
  <string>3.0.0</string>
  <key>CFBundleIconFile</key>
  <string>4x_logo</string>
  <key>CFBundlePackageType</key>
  <string>APPL</string>
  <key>NSHighResolutionCapable</key>
  <true/>
</dict>
</plist>
PLIST

SZ=$(stat -f%z "$MACOS_DIR/4xBrowser")
echo "Built 4xBrowser.app (binary: $SZ bytes)"
