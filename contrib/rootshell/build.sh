#!/bin/bash
# Build both arm64 variants from an immutable archive and its pinned dependencies.
set -euo pipefail
port=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$port/../.." && pwd)
out="$root/build/rootshell"
src="$out/source"
pin=f6705a81df5d1a48ade2314dc312382fbc85c185
helix="${HELIX_REPO:-$root/../helix}"
helix_pin=13de887ebe0c3a8b00306122643f0d2008178e1d
export GIT_CEILING_DIRECTORIES="$out"

mkdir -p "$out"
if [[ ! -d "$src" ]]; then
    staging=$(mktemp -d "$out/source.XXXXXX")
    git -C "$root" archive "$pin" | tar -xf - -C "$staging"
    # Fixes for bundled scripts that this branch lacks. Drop them at the next bump.
    (cd "$staging" && git apply "$port/src/runtime-security.patch")
    echo "$pin" > "$staging/.pin"
    mv "$staging" "$src"
fi
if [[ "$(cat "$src/.pin")" != "$pin" ]]; then
    echo "Move build/rootshell aside before changing the upstream revision." >&2
    exit 1
fi
queries=$(mktemp -d "$out/helix.XXXXXX")
trap 'rm -rf "$queries"' EXIT
git -C "$helix" archive "$helix_pin" runtime/queries LICENSE | tar -xf - -C "$queries"
cp "$queries/LICENSE" "$out/Helix-LICENSE"

cmake -S "$src/cmake.deps" -B "$src/.deps" -G Ninja -DMAKE_PRG=/usr/bin/make
cmake --build "$src/.deps" -j10
python3 "$port/build/loader.py" "$src/runtime"
cmake -S "$src" -B "$src/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_TRANSLATIONS=OFF
cmake --build "$src/build" -j10
python3 -B "$port/build/runtime.py" "$src" "$out/NvimRuntime" \
    "$port/src/SharedGrammars.h" "$queries/runtime/queries"

for sdk in iphoneos iphonesimulator; do
    python3 "$port/build/build.py" "$src" "$out/$sdk" "$sdk"
done
staging=$(mktemp -d "$out/xcframework.XXXXXX")
xcodebuild -create-xcframework \
    -framework "$out/iphoneos/nvim.framework" \
    -framework "$out/iphonesimulator/nvim.framework" \
    -output "$staging/nvim.xcframework"
rm -rf "$out/nvim.xcframework"
mv "$staging/nvim.xcframework" "$out/"
rmdir "$staging"
