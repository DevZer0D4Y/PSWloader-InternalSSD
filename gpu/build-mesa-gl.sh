#!/bin/bash
# build-mesa-gl.sh v1.0 - builds the OpenGL driver amdgpu_wddm_gl.dll (Mesa zink + WGL) with the PS5 fixes.
# Base: D-Ogi/mesa-amdgpu-wddm branch t36/f5-bd238-gl-icd (7906871a, the GL driver of the shipped GPU package).
# Patch: mesa-gl-zink-overflow-timeout-7906871a.patch (Minecraft 26.x "Failed to wait for frame completion").
# Toolchain: MinGW-w64 cross (x86_64-w64-mingw32-gcc), meson, ninja, python3-mako, bison, flex. Output: $OUT/amdgpu_wddm_gl.dll
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
W=${W:-$PWD/mesa-gl-work}; SRC=${SRC:-$W/mesa}; B=${B:-$W/build}; OUT=${OUT:-$W}
BASE=7906871a9d179648d6278c209d94a20904dd6500
if [ ! -d "$SRC/.git" ] && [ ! -f "$SRC/.git" ]; then
  git clone --filter=blob:none https://github.com/D-Ogi/mesa-amdgpu-wddm.git "$SRC"
  git -C "$SRC" checkout -q "$BASE"
  git -C "$SRC" apply "$HERE/mesa-gl-zink-overflow-timeout-7906871a.patch"
fi
if [ ! -f "$B/build.ninja" ]; then
  meson setup "$B" "$SRC" --cross-file "$HERE/mesa-gl-mingw64.cross" --buildtype=release -Db_ndebug=true \
    -Dgallium-drivers=zink -Dvulkan-drivers= -Dplatforms=windows -Dllvm=disabled -Dgallium-rusticl=false \
    -Dgallium-va=disabled -Dgallium-d3d10umd=false -Dshared-glapi=enabled -Dgles1=disabled -Dgles2=enabled -Dopengl=true \
    -Dzstd=enabled -Dzlib=enabled -Dexpat=disabled -Dmicrosoft-clc=disabled -Dspirv-to-dxil=false -Dbuild-tests=false \
    -Dvalgrind=disabled -Dlibunwind=disabled -Dzlib:default_library=static -Dzstd:default_library=static
fi
ninja -C "$B" src/gallium/targets/wgl/libgallium_wgl.dll
x86_64-w64-mingw32-strip -o "$OUT/amdgpu_wddm_gl.dll" "$B/src/gallium/targets/wgl/libgallium_wgl.dll"
# only system DLLs may be imported (no libz/libzstd/libgcc next to the driver)
if x86_64-w64-mingw32-objdump -p "$OUT/amdgpu_wddm_gl.dll" | grep 'DLL Name' | grep -viE 'advapi32|gdi32|kernel32|msvcrt|api-ms-win|user32'; then
  echo "unexpected import" >&2; exit 1
fi
sha256sum "$OUT/amdgpu_wddm_gl.dll"
