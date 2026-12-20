#!/usr/bin/env bash
# Builds tests/fiber_switch_test.c for 32-bit ARM, in Thumb and in ARM state, and runs it under
# QEMU user-mode emulation. -D__ANDROID__ selects the hand-written context switch in
# src/fiber.c (the assembly does not depend on the C library). Needs:
#   gcc-arm-linux-gnueabihf libc6-dev-armhf-cross qemu-user-static
set -euo pipefail
cd "$(dirname "$0")/../.."
out="${TMPDIR:-/tmp}/fiber_arm32"
mkdir -p "$out"
status=0
for mode in thumb arm; do
  for opt in -O0 -O2; do
    exe="$out/fiber_switch_test_${mode}${opt}"
    arm-linux-gnueabihf-gcc -m"$mode" "$opt" -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=hard \
      -D__ANDROID__ -Wall -Wextra -static -o "$exe" tests/fiber_switch_test.c src/fiber.c
    echo "== $mode $opt"
    if qemu-arm-static "$exe"; then :; else echo "FAILED: $mode $opt"; status=1; fi
  done
done
exit $status
