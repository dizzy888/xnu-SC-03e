#!/usr/bin/env bash
# Build the SC-03E (Exynos 4412) kernel on a Linux host.
# All generated files stay inside this checkout (BUILD/).
#
#   bash tools/build-sc03e.sh            # RELEASE ARM EXYNOS4412_SC03E
#   KERNEL_CONFIG=DEBUG bash tools/build-sc03e.sh
set -euo pipefail
repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
export XNU_LINUX_PREFIX=${XNU_LINUX_PREFIX:-$HOME/.local/xnu-linux}
export PATH="$XNU_LINUX_PREFIX/bin:$HOME/toolchain/usr/bin:$PATH"
for tool in clang ld64 mig unifdef; do
    command -v "$tool" >/dev/null || { echo "Missing XNU tool: $tool" >&2; exit 1; }
done
# Native post-processing tools (setsegname / kextsymboltool) built against
# cctools-port so the final link produces the symbol sets.
cctools=${XNU_CCTOOLS_SOURCE:-$HOME/.local/xnu-deps/src/cctools-port/cctools}
deps=${XNU_HOST_DEPS:-$HOME/.local/xnu-deps/root/usr}
native_flags=(-w -fuse-ld=bfd -D__private_extern__=extern -D__LITTLE_ENDIAN__=1
    -I"$cctools/include" -idirafter "$cctools/include/foreign" -I"$deps/include")
setup="$repo/BUILD/obj/SETUP"
mkdir -p "$setup/setsegname" "$setup/kextsymboltool" "$setup/config"
if [ ! -x "$setup/setsegname/setsegname" ]; then
    "${HOSTCC:-cc}" "${native_flags[@]}" "$repo/SETUP/setsegname/setsegname.c" \
        "$cctools/libmacho/.libs/libmacho.a" -o "$setup/setsegname/setsegname"
fi
if [ ! -x "$setup/kextsymboltool/kextsymboltool" ]; then
    "${HOSTCC:-cc}" "${native_flags[@]}" "$repo/SETUP/kextsymboltool/kextsymboltool.c" \
        "$cctools/libmacho/.libs/libmacho.a" "$cctools/libstuff/.libs/libstuff.a" \
        "$deps/lib/x86_64-linux-gnu/libuuid.a" -lstdc++ -o "$setup/kextsymboltool/kextsymboltool"
fi
# Seed pre-generated SETUP/config bison/flex outputs when host lacks bison/flex.
if ! command -v bison >/dev/null 2>&1 || ! command -v flex >/dev/null 2>&1; then
    for f in parser.c parser.h lexer.yy.c lexer.yy.h; do
        if [ ! -f "$setup/config/$f" ]; then
            cp "$repo/tools/linux-toolchain/config-generated/$f" "$setup/config/$f"
            touch "$setup/config/$f"
        fi
    done
fi
# .SHELLFLAGS=-ec: recursive recipes use shell loops; never let a later
# successful step hide a failed compile/link.
exec make -C "$repo" '.SHELLFLAGS=-ec' \
    TARGET_CONFIGS="${KERNEL_CONFIG:-RELEASE} ARM EXYNOS4412_SC03E" \
    XCRUN="$XNU_LINUX_PREFIX/bin/xcrun" \
    LD64_WRAPPER="$XNU_LINUX_PREFIX/bin/ld64" \
    HOST_CC="$repo/tools/linux-toolchain/bin/host-cc" \
    SDKROOT=macosx -j"${JOBS:-8}" "$@"
