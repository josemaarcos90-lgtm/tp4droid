#!/bin/sh
# Builds the Linux release in Docker (tools/linux/Dockerfile) and writes it to OUT: a .tar.gz
# with the launcher, the game, an icon and a .desktop file. With APPIMAGE=1 it also makes an
# AppImage, which needs linuxdeploy (downloaded from its GitHub releases).
#
#   tools/package_linux.sh dist [version] [x86_64|aarch64]
#
# On a Mac this needs Docker (for example Colima); x86_64 runs through Rosetta on Apple Silicon.
# The AppImage's program is the game with the launcher built in (TG_LAUNCHER_INPROCESS).
set -e
OUT=$1
VERSION=${2:-1.0.0}
ARCH=${3:-x86_64}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
case $ARCH in
  x86_64) PLATFORM=linux/amd64 ;;
  aarch64) PLATFORM=linux/arm64 ;;
  *) echo "unknown arch $ARCH"; exit 1 ;;
esac
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
docker build --platform $PLATFORM -t tp4droid-linux:$ARCH "$ROOT/tools/linux"
docker run --rm --platform $PLATFORM -v "$ROOT":/src:ro -v "$OUT":/out -e VERSION=$VERSION -e ARCH=$ARCH -e APPIMAGE=${APPIMAGE:-0} \
  tp4droid-linux:$ARCH sh -ec '
    cmake -S /src -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_QUIET=ON
    cmake --build /build --target topgear topgear-launcher
    APP=/AppDir
    mkdir -p $APP/usr/bin $APP/usr/share/applications $APP/usr/share/icons/hicolor/512x512/apps
    # One program: the game, which opens the launcher first when started with no arguments.
    cp /build/topgear $APP/usr/bin/tp4droid
    cp /src/branding/icon-512.png $APP/usr/share/icons/hicolor/512x512/apps/tp4droid.png
    # Library art for the launcher button Add to Steam (branding/make_logo.py steam).
    mkdir -p $APP/usr/share/tp4droid/steam
    cp /src/branding/steam/*.png $APP/usr/share/tp4droid/steam/
    printf "[Desktop Entry]\nType=Application\nName=TP4Droid\nComment=Top Gear, Top Gear 2 and Top Gear 3000 with your own cartridge dumps\nExec=tp4droid\nIcon=tp4droid\nCategories=Game;\nTerminal=false\n" \
      > $APP/usr/share/applications/tp4droid.desktop
    # The .tar.gz: run ./tp4droid. libcurl (RetroAchievements) comes from the system.
    T=/tmp/TP4Droid-$VERSION-linux-$ARCH
    mkdir -p $T
    cp $APP/usr/bin/tp4droid $T/
    cp $APP/usr/share/icons/hicolor/512x512/apps/tp4droid.png $T/
    sed "s|^Exec=.*|Exec=tp4droid|" $APP/usr/share/applications/tp4droid.desktop > $T/tp4droid.desktop
    tar -C /tmp -czf /out/TP4Droid-$VERSION-linux-$ARCH.tar.gz TP4Droid-$VERSION-linux-$ARCH
    [ "$APPIMAGE" = 1 ] || exit 0
    cd /tmp
    curl -fsSLO https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-$ARCH.AppImage
    chmod +x linuxdeploy-$ARCH.AppImage
    # The AppImage mark (bytes 8-10 of the ELF header) makes Rosetta and some binfmt setups
    # refuse to run it: blank it in this copy (only "is this an AppImage" checks read it).
    printf "\000\000\000" | dd of=linuxdeploy-$ARCH.AppImage bs=1 seek=8 count=3 conv=notrunc 2>/dev/null
    export APPIMAGE_EXTRACT_AND_RUN=1 LDAI_OUTPUT=/out/TP4Droid-$VERSION-$ARCH.AppImage
    ./linuxdeploy-$ARCH.AppImage --appdir $APP --executable $APP/usr/bin/tp4droid \
      --desktop-file $APP/usr/share/applications/tp4droid.desktop \
      --icon-file $APP/usr/share/icons/hicolor/512x512/apps/tp4droid.png --output appimage
  '
ls -la "$OUT"/TP4Droid-$VERSION-*
