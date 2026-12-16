# Building TP4Droid for Android

## What you need

- JDK 17
- The Android SDK with platform 35, NDK 27.2.12479018 and CMake 3.31.6
- A file `android/local.properties` with `sdk.dir=/path/to/your/sdk`, or `ANDROID_HOME` set

SDL 3.2.24 is downloaded by CMake in the first build.

## Build and install

```bash
cd android && ./gradlew assembleRelease
```

```bash
adb install -r app/build/outputs/apk/release/app-release.apk
```

The APK is for 64-bit ARM only. Without `android/keystore.properties` (storeFile,
storePassword, keyAlias, keyPassword) it is signed with your debug key, so it can't update a
copy installed from this repository's releases: uninstall that one first.

## Where things are

- `app/src/main/java/io/github/cricastrocoli/tp4droid`: the launcher, the touch controls, the
  game's menu, the ROM import, RetroAchievements and the updates.
- `app/src/main/java/org/libsdl/app`: SDL's own Android classes.
- `../src`: the games. `src/port`, `src/port2` and `src/port3` are Top Gear, Top Gear 2 and
  Top Gear 3000; `src/md` is the Mega Drive and its Top Gear 2; `src/main.c` is the app.

ROMs, settings, ghosts and saves are kept in
`Android/data/io.github.cricastrocoli.tp4droid/files/`.

## Tests

They run on a computer. The ones that play the games need your own ROMs:

```bash
cmake -G Ninja -B build-tests -DTG_BUILD_FRONTEND=OFF -DTG_TEST_ROM="/path/Top Gear (USA).sfc"
```

`TG2_TEST_ROM`, `TG3_TEST_ROM` and `TG2_MD_TEST_ROM` name the other three. Then build with
`cmake --build build-tests` and run `ctest --test-dir build-tests`.
