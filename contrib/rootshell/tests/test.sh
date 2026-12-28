#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../../.."
out="$PWD/build/rootshell"
tmp=$(mktemp -d /private/tmp/neovim-test.XXXXXX)
echo "Test directory $tmp"
for pane in 0 1; do
    mkdir -p "$tmp/$pane/work"
    cp contrib/rootshell/tests/{check,workers,linger,closing,pool,request,boundary}.lua "$tmp/$pane/"
done
printf 'first\nsecond\n' > "$tmp/0/a file.txt"
cat > "$tmp/0/script.lua" <<'LUA'
io.stdout:write(arg[1], arg[2])
io.stderr:write('script error stream')
LUA
lazy=()
if [[ -n "${LAZY_CHECKOUT:-}" ]]; then
    # Test upstream sources without rewriting plugin files.
    mkdir "$tmp/0/lazy.nvim"
    git -C "$LAZY_CHECKOUT" archive 85c7ff3711b730b4030d03144f6db6375044ae82 | tar -xf - -C "$tmp/0/lazy.nvim"
    mkdir -p "$tmp/0/.config/nvim" "$tmp/0/example/lua"
    cp contrib/rootshell/tests/lazy.lua "$tmp/0/.config/nvim/init.lua"
    echo 'return { value = 42 }' > "$tmp/0/example/lua/example.lua"
    lazy=(lazy)
fi
fw="$out/iphonesimulator/nvim.framework"
helix="${HELIX_ARCHIVE:-../helix/target/aarch64-apple-ios-sim/release/libhelix_ios.a}"
xcrun --sdk iphonesimulator clang -target arm64-apple-ios18.0-simulator -Icontrib/rootshell/src \
    contrib/rootshell/tests/probe.c "$helix" -F"$out/iphonesimulator" -framework nvim -lc++ \
    -Wl,-rpath,"$out/iphonesimulator" -o "$tmp/probe"
nm -gU "$fw/nvim" | awk '/ T _tree_sitter_[a-z_]+$/ && !/external_scanner/ {print $NF}' | sort > "$tmp/native"
diff -u <(printf '_tree_sitter_%s\n' query vim vimdoc) "$tmp/native"
xcrun simctl spawn "${1:?Pass the booted simulator UDID}" "$tmp/probe" "$tmp" "$out/NvimRuntime" ${lazy[@]+"${lazy[@]}"} > "$tmp/display"
if [[ -n "${LAZY_CHECKOUT:-}" ]]; then
    if [[ -f "$tmp/0/lazy-error" ]]; then cat "$tmp/0/lazy-error"; exit 1; fi
    cat "$tmp/0/lazy-ok"
    find "$tmp/0/.cache" -name '*.luac' | grep -F 'example.luac'
fi
diff -u <(printf '123\n37\n') "$tmp/0/fallback"
diff -u <(printf '131\n42\nghostty\nlight\n') "$tmp/0/dims"
diff -u <(printf 'dark\n') "$tmp/0/dark"
diff -u <(printf 'light\n') "$tmp/0/pinned"
echo 'Shared grammars, shell, RPC, isolation, resize and theme tests passed'
for pane in 0 1; do diff -u <(echo ok) "$tmp/$pane/workers"; done
grep -q 'done' "$tmp/1/linger"
grep -q 'done' "$tmp/1/flushed"
if ls "$tmp/1"/forbidden-* 2>/dev/null; then exit 1; fi
echo 'Worker thread tests passed'
grep -q 'Usage:' "$tmp/0/help.out"
grep -q 'NVIM v0.13.1-dev' "$tmp/1/version.out"
grep -q 'NVIM v0.13.1-dev' "$tmp/0/version.out"
grep -q 'bad-option' "$tmp/0/invalid.err"
test -s "$tmp/0/api.out"
test -s "$tmp/0/startup.log"
grep -q 'out-ok' "$tmp/0/commands.out"
grep -q '42' "$tmp/0/commands.err"
grep -q 'two words-n' "$tmp/0/script.out"
grep -q 'script error stream' "$tmp/0/script.err"
grep -q 'a file.txt-name' "$tmp/0/edit.out"
test ! -s "$tmp/0/edit.err"
echo 'CLI argument and stream tests passed'
