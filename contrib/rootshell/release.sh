#!/bin/bash
# Prepare a matched pair of release archives. Publishing is a separate step.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out="$root/build/rootshell"
version=${1:?Pass a release version such as v0.1.0}
[[ "$version" =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]] || exit 2
cd "$out"
for slice in ios-arm64 ios-arm64-simulator; do
    fw="nvim.xcframework/$slice/nvim.framework"
    lipo -verify_arch arm64 "$fw/nvim"
    for header in rootshell.h SharedGrammars.h; do
        cmp "$root/contrib/rootshell/src/$header" "$fw/Headers/$header"
    done
done
test -s NvimRuntime/plugin/rootshell.lua
test -s NvimRuntime/doc/tags
dist=$(mktemp -d "$out/release.XXXXXX")
trap 'rm -rf "$dist"' EXIT
{
    echo "Neovim for rootshell $version (modified Neovim 0.13.1-dev, release-0.13 at b7883dda3d)"
    echo "https://github.com/kitknox/neovim-rootshell/tree/$version"
    echo "Helix highlighting queries adapted from https://github.com/kitknox/helix-rootshell/tree/v0.1.10/runtime/queries"
    for license in source/LICENSE.txt Helix-LICENSE source/src/{mpack/LICENSE-MIT,lpeg/LICENSE,xdiff/COPYING} \
        source/.deps/build/src/{libuv/LICENSE,libuv/LICENSE-extra,lua_compat53/LICENSE,luajit/COPYRIGHT,luv/LICENSE.txt,unibilium/LICENSE,utf8proc/LICENSE.md,treesitter/LICENSE,treesitter_{vim,vimdoc,query}/LICENSE}; do
        printf '\n--- %s ---\n' "$license"
        cat "$license"
    done
    printf '\n--- Lua CJSON ---\n'
    sed -n '1,/^ \*\//p' source/src/cjson/lua_cjson.c
    printf '\n--- Klib ---\n'
    sed -n '1,/^$/p' source/src/klib/kvec.h
} > "$dist/THIRD_PARTY_NOTICES.txt"
cp "$dist/THIRD_PARTY_NOTICES.txt" NvimRuntime/
for item in nvim.xcframework NvimRuntime; do
    COPYFILE_DISABLE=1 zip -q -X -r "$dist/$item.zip" "$item" -x '*.DS_Store' '*/._*'
done
(cd "$dist" && shasum -a 256 *.zip THIRD_PARTY_NOTICES.txt >SHA256SUMS)
# Publish the runtime alongside the binary pin in the Swift package.
rsync -a --delete --exclude '.DS_Store' --exclude '._*' NvimRuntime/ "$root/Sources/NeovimRuntime/NvimRuntime/"
checksum=$(swift package compute-checksum "$dist/nvim.xcframework.zip")
cat >"$root/Package.swift" <<SWIFT
// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "neovim-rootshell",
    platforms: [.iOS("18.0")],
    products: [.library(name: "nvim", targets: ["nvim", "NeovimRuntime"])],
    targets: [
        .target(
            name: "NeovimRuntime",
            resources: [.copy("NvimRuntime")]
        ),
        .binaryTarget(
            name: "nvim",
            url: "https://github.com/kitknox/neovim-rootshell/releases/download/$version/nvim.xcframework.zip",
            checksum: "$checksum"
        )
    ]
)
SWIFT
(cd "$root" && swift package dump-package >/dev/null)
mkdir -p "$out/dist"
cp "$dist"/* "$out/dist/"
cat "$out/dist/SHA256SUMS"
