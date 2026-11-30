#!/usr/bin/env bash
# Builds the QEMU that SimulIDE runs ESP32-S3 firmware in: the tools/qemu/qemu submodule,
# github.com/dakom/qemu (Espressif's QEMU plus SimulIDE's commits on main). Output is a
# self-contained install:
#
#   <out>/bin/qemu-system-xtensa[.exe]     (+ the libraries it needs, next to it or in lib/)
#   <out>/share/qemu/esp32s3_rev0_rom.bin  (the ESP32-S3 boot ROM; -L points here)
#
# Usage:  tools/qemu/build-qemu.sh [out_dir]      (default: build_XX/qemu)
#
# Then SimulIDE's build copies <out> into the app (data/qemu, or Contents/Resources/qemu on
# macOS): see "QEMU for the ESP32-S3" in SimulIDE.pri.
#
# Needs: git, python3, ninja, pkg-config, and glib, pixman, libgcrypt dev packages
#   macOS:   brew install glib pixman libgcrypt ninja pkgconf
#   Linux:   apt install git python3 python3-venv ninja-build pkg-config libglib2.0-dev
#                        libpixman-1-dev libgcrypt20-dev patchelf
#   Windows: MSYS2 MINGW64 shell, pacman -S git mingw-w64-x86_64-{gcc,glib2,libgcrypt,libiconv,
#                        ninja,pixman,pkg-config,python}
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=$(mkdir -p "${1:-$root/build_XX/qemu}" && cd "${1:-$root/build_XX/qemu}" && pwd)
src=$here/qemu                # The submodule
build=$here/build/qemu        # Out of tree: the submodule stays clean
jobs=$( (nproc || sysctl -n hw.ncpu) 2>/dev/null || echo 4)

# 1. Sources: the submodule (shallow: only the commit SimulIDE pins)
if [ ! -f "$src/configure" ]; then
    git -C "$root" submodule update --init --depth 1 tools/qemu/qemu
fi
# The protocol header exists in both repos and must be the same file
if ! cmp -s "$root/src/microsim/cores/esp32s3/simulide_bridge_proto.h" \
            "$src/include/hw/misc/simulide_bridge_proto.h"; then
    echo "simulide_bridge_proto.h differs between SimulIDE and tools/qemu/qemu:" >&2
    echo "copy SimulIDE's into the qemu repo, commit and push it there, and update the submodule." >&2
    exit 1
fi

# 2. Build: only what an ESP32-S3 needs, no display, no audio, no network backends
mkdir -p "$build" && cd "$build"
if [ ! -f build.ninja ]; then
    extra=()
    case "$(uname -s)" in MINGW*|MSYS*) extra+=(--static) ;; esac
    "$src/configure" --target-list=xtensa-softmmu --without-default-features \
        --enable-gcrypt --enable-pixman --disable-slirp --enable-stack-protector \
        --python=python3 --prefix="$out" --bindir=bin --datadir=share/qemu --with-suffix="" \
        --with-pkgversion="simulide" ${extra[@]+"${extra[@]}"}
fi
exe=qemu-system-xtensa
case "$(uname -s)" in MINGW*|MSYS*) exe=$exe.exe ;; esac   # The ninja target has the suffix
ninja -j "$jobs" "$exe"

# 3. Install just the binary and the ESP32-S3 ROM
mkdir -p "$out/bin" "$out/share/qemu"
cp "$exe" "$out/bin/"
cp "$src/pc-bios/esp32s3_rev0_rom.bin" "$out/share/qemu/"
cp "$src/COPYING" "$out/share/qemu/COPYING"
qemu_rev=$(git -C "$src" rev-parse HEAD 2>/dev/null || echo unknown)
cat > "$out/share/qemu/README.txt" <<TXT
QEMU (GNU GPL v2, see COPYING) built for SimulIDE.

Source: https://github.com/dakom/qemu commit $qemu_rev
(Espressif's QEMU, https://github.com/espressif/qemu, plus SimulIDE's commits).
SimulIDE's tools/qemu/build-qemu.sh rebuilds it.

Libraries bundled with it (lib/, or inside the .exe on Windows): pixman (MIT), libgcrypt,
libgpg-error, glib, gettext/libintl (LGPL 2.1+). Their sources are those of
the versions packaged by Homebrew / the Linux distribution / MSYS2 used for the build.

esp32s3_rev0_rom.bin: the ESP32-S3 boot ROM image as distributed in Espressif's QEMU
repository (pc-bios/).
TXT

# 4. Make it self-contained: bundle the non-system libraries it links to
case "$(uname -s)" in
Darwin)
    mkdir -p "$out/lib"
    bundle() {   # Copy $1's Homebrew/local dylibs to lib/ and point $1 at them, recursively
        local file=$1
        otool -L "$file" | tail -n +2 | awk '{print $1}' | { grep -E '^/(opt/homebrew|usr/local)/' || true; } | while read -r dep; do
            local name; name=$(basename "$dep")
            if [ ! -f "$out/lib/$name" ]; then
                cp "$dep" "$out/lib/$name"
                chmod u+w "$out/lib/$name"
                install_name_tool -id "@rpath/$name" "$out/lib/$name"
                bundle "$out/lib/$name"
            fi
            install_name_tool -change "$dep" "@rpath/$name" "$file"
        done
    }
    bundle "$out/bin/$exe"
    # Only our lib/: drop the build machine's library paths, so the bundle is what gets tested
    otool -l "$out/bin/$exe" | awk '/cmd LC_RPATH/{getline; getline; print $2}' | while read -r rp; do
        install_name_tool -delete_rpath "$rp" "$out/bin/$exe"
    done
    install_name_tool -add_rpath "@executable_path/../lib" "$out/bin/$exe"
    # Re-sign after editing (ad hoc; QEMU's build signs with its entitlements the same way)
    for f in "$out"/lib/*.dylib; do codesign --force -s - "$f"; done
    codesign --force -s - --entitlements "$src/accel/hvf/entitlements.plist" "$out/bin/$exe" 2>/dev/null \
        || codesign --force -s - "$out/bin/$exe"
    ;;
Linux)
    mkdir -p "$out/lib"
    ldd "$out/bin/$exe" | awk '/=> \//{print $3}' \
        | grep -vE '/(libc|libm|libpthread|libdl|librt|libresolv|libutil|libanl|libnss[^/]*|libgcc_s|libstdc\+\+|ld-linux)[.-]' \
        | xargs -r -I{} cp -L {} "$out/lib/"
    if command -v patchelf >/dev/null; then
        patchelf --set-rpath '$ORIGIN/../lib' "$out/bin/$exe"
    else
        echo "patchelf not found: bin/$exe will look for its libraries on the system" >&2
    fi
    ;;
MINGW*|MSYS*)
    # Static build: only the MinGW runtime DLLs it still needs, next to the .exe
    ldd "$out/bin/$exe" | awk '/mingw64/{print $3}' | xargs -r -I{} cp {} "$out/bin/"
    ;;
esac

echo "QEMU for SimulIDE installed in $out"
"$out/bin/$exe" --version | head -1
