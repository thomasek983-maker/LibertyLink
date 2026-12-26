#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Compile-only / dylib-link source validation. No game, no activation.
set -euo pipefail
die(){ printf 'Mac mouse source validation: %s\n' "$*" >&2; exit 1; }
[[ $# == 3 ]] || die 'usage: bash validate_apple.sh {objects|link} <clean public pinned x86recomp checkout> <NEW output directory>'
mode=$1
[[ $mode == objects || $mode == link ]] || die 'mode must be objects or link'
[[ $(uname -s) == Darwin && $(uname -m) == arm64 ]] || die 'requires a native Apple ARM64 runner, not Linux/Rosetta'
HERE=$(cd "$(dirname "$0")" && pwd -P)
PIN=81f4bd71c2bf61ebb39fc3ec361c2be406ad91e3
verify_pin(){
  local repo=$1 pin=$2
  [[ -d "$repo" ]] || die 'missing reviewed public dependency checkout'
  [[ $(git -C "$repo" rev-parse HEAD) == "$pin" ]] || die 'public source pin mismatch'
  [[ -z $(git -C "$repo" status --porcelain --untracked-files=normal) ]] || die 'reviewed source checkout must be clean'
}
input=$(cd "$2" && pwd -P)
verify_pin "$input" "$PIN"
[[ ! -e "$3" && ! -L "$3" ]] || die 'output path must not exist'
parent=$(cd "$(dirname "$3")" && pwd -P)
output="$parent/$(basename "$3")"
case "$output/" in "$input/"*) die 'output must be outside the original source checkout';; esac
mkdir -m 700 "$output"
# No user/game content is consulted. Never run a game, load generated images,
# activate the experimental provider, or install/link libraries system-wide.
unset LLMP_MAC_MOUSE_EXPERIMENT GTAIV_GAME_DIR
export PYTHONDONTWRITEBYTECODE=1
runtime="$output/x86recomp"
git clone --local --no-hardlinks --no-checkout "$input" "$runtime"
git -C "$runtime" checkout --detach "$PIN"
verify_pin "$runtime" "$PIN"
python3 "$HERE/test_source.py" "$runtime"
python3 "$HERE/patch_runtime.py" "$runtime"
git -C "$runtime" diff --check
sdk=$(xcrun --sdk macosx --show-sdk-path)
sdkversion=$(xcrun --sdk macosx --show-sdk-version)
cc=$(xcrun --sdk macosx --find clang)
cxx=$(xcrun --sdk macosx --find clang++)
[[ -d "$sdk" && -x "$cc" && -x "$cxx" ]] || die 'genuine Xcode macOS SDK/Apple compiler unavailable'
[[ $sdkversion =~ ^[0-9]+(\.[0-9]+)*$ ]] || die 'unexpected SDK version'
sdkmajor=${sdkversion%%.*}
(( sdkmajor >= 15 )) || die 'macOS 15+ SDK required'
# Installed/approved SDL prefix only; no dependency installation in this script.
if [[ -z ${SDL3_PREFIX:-} ]]; then
  command -v brew >/dev/null || die 'set SDL3_PREFIX to installed approved SDL3'
  SDL3_PREFIX=$(brew --prefix sdl3)
fi
[[ -f "$SDL3_PREFIX/include/SDL3/SDL.h" ]] || die 'genuine installed SDL3 headers required'
printf 'x86recomp=%s\nmode=%s\nsdk=%s\nSDL header SHA256=' "$PIN" "$mode" "$sdkversion"
shasum -a 256 "$SDL3_PREFIX/include/SDL3/SDL.h" | awk '{print $1}'
"$cxx" --version
# This is the actual upstream TU, not the facade test. Mirror standalone
# CMake shared-library flags for RelWithDebInfo (C++20 GNU extensions enabled).
mkdir "$output/objects"
for tu in user32_window.cpp user32_input.cpp dinput8.cpp; do
  target=recomp_runtime
  [[ $tu != dinput8.cpp ]] || target=recomp_dinput8
  obj="$output/objects/${tu%.cpp}.o"
  "$cxx" -target arm64-apple-macos15.0 -isysroot "$sdk" \
    -std=gnu++20 -O2 -g -DNDEBUG -fPIC -ftls-model=initial-exec \
    "-D${target}_EXPORTS" -I"$runtime/src" -isystem "$SDL3_PREFIX/include" \
    -c "$runtime/src/runtime/hle/$tu" -o "$obj"
  [[ $(xcrun lipo -archs "$obj") == arm64 ]] || die 'unexpected object architecture'
  file "$obj"
done
# Inspect the actual generated object symbols; do not execute them.
xcrun nm -gU "$output/objects/user32_window.o" > "$output/window-symbols.txt"
xcrun nm -gU "$output/objects/user32_input.o" > "$output/input-symbols.txt"
xcrun nm -u "$output/objects/dinput8.o" > "$output/dinput-imports.txt"
grep -Fq TrainerMouseRequest "$output/window-symbols.txt"
grep -Fq TrainerMouseRead "$output/window-symbols.txt"
grep -Fq SetTrainerMouseQuiesce "$output/input-symbols.txt"
grep -Fq TrainerMouseQuiesce "$output/input-symbols.txt"
grep -Fq SetTrainerMouseQuiesce "$output/dinput-imports.txt"
printf '%s\n' 'PASS APPLE_ARM64_ACTUAL_OBJECTS (not linked, not loaded, not gameplay verified)'
[[ $mode == link ]] || exit 0

# The standalone upstream CMake target links the real runtime/DI dylibs.
# A full configure also resolves development tools/dependencies even when
# not built. Require explicit pre-reviewed pinned public source inputs;
# no FetchContent downloads, no Homebrew installs, no game/lifter target.
(( sdkmajor >= 26 )) || die 'link mode requires macOS 26+ SDK (MetalFX temporal denoiser declarations)'
: "${SOFTFLOAT_SRC:?set path to clean public SoftFloat 5c06db33 checkout}"
: "${COREMATH_SRC:?set path to clean public CORE-MATH 74fcd109 checkout}"
: "${ZYDIS_SRC:?set path to clean public Zydis a2278f1d checkout with pinned Zycore submodule}"
verify_pin "$SOFTFLOAT_SRC" 5c06db33fc1e2130f67c045327b0ec949032df1d
verify_pin "$COREMATH_SRC" 74fcd1094a316164c94481f40f5c9658439bee63
verify_pin "$ZYDIS_SRC" a2278f1d254e492f6a6b39f6cb5d1f5d515659dc
SOFTFLOAT_SRC=$(cd "$SOFTFLOAT_SRC" && pwd -P)
COREMATH_SRC=$(cd "$COREMATH_SRC" && pwd -P)
ZYDIS_SRC=$(cd "$ZYDIS_SRC" && pwd -P)
zycore_pin=$(git -C "$ZYDIS_SRC" ls-tree HEAD dependencies/zycore | awk '$1 == "160000" {print $3}')
[[ $zycore_pin =~ ^[a-f0-9]{40}$ ]] || die 'missing exact Zycore gitlink'
verify_pin "$ZYDIS_SRC/dependencies/zycore" "$zycore_pin"
if [[ -z ${GLSLANG_PREFIX:-} || -z ${SPIRV_CROSS_PREFIX:-} || -z ${LLVM_PREFIX:-} ]]; then
  command -v brew >/dev/null || die 'set GLSLANG_PREFIX, SPIRV_CROSS_PREFIX and LLVM_PREFIX'
  GLSLANG_PREFIX=${GLSLANG_PREFIX:-$(brew --prefix glslang)}
  SPIRV_CROSS_PREFIX=${SPIRV_CROSS_PREFIX:-$(brew --prefix spirv-cross)}
  LLVM_PREFIX=${LLVM_PREFIX:-$(brew --prefix llvm@22)}
fi
[[ -x "$GLSLANG_PREFIX/bin/glslangValidator" && -x "$SPIRV_CROSS_PREFIX/bin/spirv-cross" ]] || die 'missing actual shader tools'
[[ -f "$LLVM_PREFIX/lib/libLLVMDemangle.a" ]] || die 'missing LLVM 22 demangler static library'
command -v cmake >/dev/null && command -v ninja >/dev/null && command -v pkg-config >/dev/null || die 'CMake >=3.25, Ninja and pkg-config required'
# Explicit package prefixes; source overrides are the reviewed exact git pins.
# FFMPEG is optional for these targets; audio/video libraries aren't requested.
cmake -S "$runtime" -B "$output/build" -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_COMPILER="$cc" -DCMAKE_CXX_COMPILER="$cxx" -DCMAKE_OBJCXX_COMPILER="$cxx" \
  -DCMAKE_CXX_STANDARD=20 -DCMAKE_CXX_STANDARD_REQUIRED=ON \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
  -DCMAKE_OSX_SYSROOT="$sdk" \
  -DCMAKE_PREFIX_PATH="$SDL3_PREFIX;$GLSLANG_PREFIX;$SPIRV_CROSS_PREFIX" \
  -DCMAKE_FIND_USE_PACKAGE_REGISTRY=FALSE -DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=FALSE \
  -DRECOMP_LLVM_ROOT="$LLVM_PREFIX" -DRECOMP_LLVM_DEMANGLE="$LLVM_PREFIX/lib/libLLVMDemangle.a" \
  -DRECOMP_GLSLANG="$GLSLANG_PREFIX/bin/glslangValidator" \
  -DRECOMP_SPIRV_CROSS="$SPIRV_CROSS_PREFIX/bin/spirv-cross" -DDXVK_NATIVE_DIR= \
  -DFETCHCONTENT_FULLY_DISCONNECTED=ON \
  -DFETCHCONTENT_SOURCE_DIR_SOFTFLOAT="$SOFTFLOAT_SRC" \
  -DFETCHCONTENT_SOURCE_DIR_COREMATH="$COREMATH_SRC" \
  -DFETCHCONTENT_SOURCE_DIR_ZYDIS="$ZYDIS_SRC"
cmake --build "$output/build" --target recomp_runtime recomp_dinput8 --parallel 2
runtime_lib="$output/build/librecomp_runtime.dylib"
di_lib="$output/build/librecomp_dinput8.dylib"
for lib in "$runtime_lib" "$di_lib"; do
  [[ -f "$lib" && $(xcrun lipo -archs "$lib") == arm64 ]] || die 'expected ARM64 dylib missing'
  file "$lib"
done
xcrun nm -gU "$runtime_lib" > "$output/runtime-exports.txt"
xcrun nm -u "$di_lib" > "$output/dinput-dylib-imports.txt"
xcrun otool -L "$di_lib" > "$output/dinput-linkage.txt"
grep -Fq TrainerMouseRequest "$output/runtime-exports.txt"
grep -Fq TrainerMouseRead "$output/runtime-exports.txt"
grep -Fq SetTrainerMouseQuiesce "$output/runtime-exports.txt"
grep -Fq SetTrainerMouseQuiesce "$output/dinput-dylib-imports.txt"
grep -Fq librecomp_runtime.dylib "$output/dinput-linkage.txt"
printf '%s\n' 'PASS APPLE_ARM64_RUNTIME_DYLIB_LINK (not loaded, no gameplay or mouse activation verified)'
