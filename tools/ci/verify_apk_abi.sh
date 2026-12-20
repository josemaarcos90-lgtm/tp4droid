#!/usr/bin/env bash
# Checks what is really inside an APK built for 32-bit ARM: that the native libraries are there,
# that they are 32-bit ARM ELF files, that nothing is 64-bit or x86, and that the shared
# libraries they need are only ones Android itself provides. Usage: verify_apk_abi.sh app.apk
set -euo pipefail
apk="${1:?usage: verify_apk_abi.sh app.apk}"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
fail=0
bad() { echo "FAIL: $*"; fail=1; }

echo "== native libraries in the APK"
unzip -Z1 "$apk" | grep '^lib/' | sort || true
for want in lib/armeabi-v7a/libmain.so lib/armeabi-v7a/libSDL3.so; do
  unzip -Z1 "$apk" | grep -qx "$want" || bad "missing $want"
done
if unzip -Z1 "$apk" | grep -E '^lib/(arm64-v8a|x86|x86_64|armeabi)/' >/dev/null; then
  bad "the APK also holds libraries for another ABI"
fi

unzip -q -o "$apk" 'lib/armeabi-v7a/*.so' -d "$tmp"
# Libraries Android provides to native code (the NDK's stable list), plus the C++ runtime that
# the app links statically (ANDROID_STL=c++_static), so libc++_shared.so must not be needed.
allowed='^(libc|libm|libdl|liblog|libandroid|libEGL|libGLESv1_CM|libGLESv2|libGLESv3|libOpenSLES|libz|libjnigraphics|libvulkan|libaaudio|libmediandk|libnativewindow|libcamera2ndk|libstdc\+\+)\.so$'
# Libraries the APK carries itself are fine too (libmain.so needs libSDL3.so).
inapk=" $(for f in "$tmp"/lib/armeabi-v7a/*.so; do basename "$f"; done | tr '\n' ' ')"
for so in "$tmp"/lib/armeabi-v7a/*.so; do
  name="$(basename "$so")"
  echo "== $name"
  hdr="$(readelf -h "$so")"
  echo "$hdr" | grep -E 'Class|Machine|Flags' | sed 's/^ *//'
  echo "$hdr" | grep -q 'Class: *ELF32' || bad "$name is not a 32-bit ELF"
  echo "$hdr" | grep -q 'Machine: *ARM$' || bad "$name is not for 32-bit ARM"
  readelf -A "$so" | grep -E 'Tag_CPU_arch|Tag_FP_arch|Tag_Advanced_SIMD_arch|Tag_ABI_VFP_args' | sed 's/^ */  /' || true
  for need in $(readelf -d "$so" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p'); do
    if [[ "$need" =~ $allowed ]]; then echo "  needs $need (system)";
    elif [[ "$inapk" == *" $need "* ]]; then echo "  needs $need (inside the APK)";
    else bad "$name needs $need, which Android does not provide"; fi
  done
done

echo "== manifest"
aapt2="$(ls "${ANDROID_HOME:-/nonexistent}"/build-tools/*/aapt2 2>/dev/null | sort -V | tail -1 || true)"
if [[ -n "$aapt2" ]]; then
  "$aapt2" dump badging "$apk" | grep -E "^(package|sdkVersion|minSdkVersion|targetSdkVersion|native-code)" || true
  "$aapt2" dump badging "$apk" | grep -q "native-code: 'armeabi-v7a'$" || bad "native-code is not just armeabi-v7a"
  minsdk="$("$aapt2" dump badging "$apk" | sed -nE "s/^(minSdkVersion|sdkVersion):'([0-9]+)'.*/\2/p" | head -1)"
  echo "minSdkVersion: ${minsdk:-unknown}"
  [[ -n "$minsdk" ]] || bad "could not read minSdkVersion"
  [[ -z "$minsdk" || "$minsdk" -le 29 ]] || bad "minSdkVersion $minsdk is above 29 (Android 10)"
else
  echo "(aapt2 not found: manifest not checked)"
fi

if [[ $fail -ne 0 ]]; then echo "RESULT: FAILED"; exit 1; fi
echo "RESULT: ok"
