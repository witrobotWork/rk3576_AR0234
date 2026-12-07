#!/bin/sh
# Build an already configured vendor SDK; never flash or reboot.
set -eu
: "${SDK_ROOT:?Set SDK_ROOT to the full RK3576 SDK root}"
SDK_ROOT=$(cd "$SDK_ROOT" && pwd)
test -f "$SDK_ROOT/kernel-6.1/.config" || {
    echo "Configure the vendor SDK first; see docs/BUILD.md" >&2
    exit 1
}
TOOLCHAIN="$SDK_ROOT/prebuilts/gcc/linux-x86/aarch64/gcc-arm-10.3-2021.07-x86_64-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-"
CROSS_COMPILE=${CROSS_COMPILE:-$TOOLCHAIN}
test -x "${CROSS_COMPILE}gcc" || {
    echo "Cross compiler not found: ${CROSS_COMPILE}gcc" >&2
    exit 1
}
make -C "$SDK_ROOT/kernel-6.1" ARCH=arm64 \
    CROSS_COMPILE="$CROSS_COMPILE" Image -j"${JOBS:-6}"
