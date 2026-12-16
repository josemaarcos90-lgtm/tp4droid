#!/bin/sh
# Packages the Mac build as an app: the launcher is the app, the game sits in Resources
# (the launcher starts it from SDL_GetBasePath(), which is Resources in a bundle).
#
#   cmake -S . -B build-mac -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
#         -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 -DCMAKE_DISABLE_FIND_PACKAGE_SDL3=ON
#   cmake --build build-mac --target topgear topgear-launcher
#   tools/package_mac.sh build-mac dist [version]
#
# SDL3 is linked statically, so the app needs nothing installed. It is signed ad hoc (Apple
# Silicon runs nothing unsigned); without a Developer ID the first start needs right click >
# Open, or System Settings > Privacy & Security > Open Anyway.
set -e
BUILD=$1
OUT=$2
VERSION=${3:-1.0.0}
NAME=TP4Droid
ROOT=$(cd "$(dirname "$0")/.." && pwd)
APP="$OUT/$NAME.app"

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$BUILD/topgear-launcher" "$APP/Contents/MacOS/$NAME"
cp "$BUILD/topgear" "$APP/Contents/Resources/topgear"
cp "$ROOT/assets/mac-icon.icns" "$APP/Contents/Resources/AppIcon.icns"
cat > "$APP/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>$NAME</string>
  <key>CFBundleDisplayName</key><string>$NAME</string>
  <key>CFBundleExecutable</key><string>$NAME</string>
  <key>CFBundleIdentifier</key><string>io.github.cricastrocoli.tp4droid</string>
  <key>CFBundleIconFile</key><string>AppIcon</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$VERSION</string>
  <key>CFBundleVersion</key><string>$VERSION</string>
  <key>LSMinimumSystemVersion</key><string>11.0</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.racing-games</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>GCSupportsControllerUserInteraction</key><true/>
</dict>
</plist>
EOF
codesign --force -s - "$APP/Contents/Resources/topgear"
codesign --force -s - "$APP"
(cd "$OUT" && rm -f "$NAME-$VERSION-mac.zip" && ditto -c -k --keepParent "$NAME.app" "$NAME-$VERSION-mac.zip")
echo "$APP"
echo "$OUT/$NAME-$VERSION-mac.zip"
