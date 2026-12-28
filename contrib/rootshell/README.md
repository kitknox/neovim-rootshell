# Building Neovim for rootshell

Use an Apple silicon Mac with Xcode, CMake, Ninja, Python 3 and the command
line tools. Clone [helix-rootshell](https://github.com/kitknox/helix-rootshell)
beside this checkout or set `HELIX_REPO`. Both Git repositories must contain
the revisions in `build.sh`. Run the commands from the Neovim repository root.

```sh
contrib/rootshell/build.sh
python3 contrib/rootshell/build/size.py
```

The first build downloads dependencies using the checksums in Neovim's
pinned `cmake.deps/deps.txt`. The build stages upstream's release-0.13
branch at the commit in `build.sh`, applies `src/runtime-security.patch` and adds the
HelixKit 0.1.10 highlight queries in `build/rootshell`. Move that directory
aside for a clean build or before changing source pins. The output includes
`nvim.xcframework` and `NvimRuntime`. Only the Vim, Vimdoc and query parsers
are compiled into the framework. HelixKit supplies all other constructors.

## Testing

Boot an arm64 iOS simulator. Supply the Helix simulator static library in
`HELIX_ARCHIVE` if it is outside the default sibling checkout. Optional
`LAZY_CHECKOUT` points to a lazy.nvim checkout containing the 11.17.5 commit.

```sh
contrib/rootshell/tests/test.sh "$SIMULATOR_UDID"
```

The probe exercises concurrent TUI sessions, streams, CLI arguments, grammar
queries, terminal replies, shell jobs, Lua workers and a mock language server. Test real
servers and keyboard gestures in the app. The app imports the framework headers directly.

## Port layout

- `src/editor.patch` applies to the staged C sources and generated API
  headers. Review both when upgrading Neovim.
- `src/runtime-security.patch` has script fixes that the pinned commit lacks.
  Drop each one once upstream includes it.
- `src/session.c` owns the editor thread, TUI connection, environment, paths
  and resize events. Keep the host, argv and streams alive until
  `rs_nvim_run` returns.
- Editor globals are thread local, so a Lua worker (`uv.new_thread`,
  `uv.queue_work`) starts with empty copies. `RSSession` in `src/session.c`
  holds what workers share with the editor that started them: the host, event
  loop and runtime path. Reach editor state through it in any code a worker
  can run. `build/luv.py` attaches each worker to its session. Workers have
  no standard streams and cannot start other workers. On exit an editor gives
  its workers and pending libuv requests about two seconds each. Then
  `rs_nvim_run` returns, and the editor thread stays until they finish and its
  memory is freed. Nothing on that thread may use the host's streams or strings
  after `rs_return`.
- No Lua code runs after `rs_return` or in a state that is closing. Desktop
  Neovim never closes its state on exit, so scripts do not expect it. The
  collector stops, `nlua_pcall` returns nothing, `luv.py` discards callbacks and
  `build.py` makes LuaJIT skip script finalizers. Native finalizers still run.
- `build/uv.py` adapts a private libuv build. Resolve paths on the requesting
  thread before queuing work. Host tasks use synthetic IDs, never OS PIDs.
- `runtime/` contains Lua adapters. The host consumes the LSP server endpoint
  even on failure. Neovim owns the client pipe and RPC framing.
- `build/highlights.py` translates Helix scopes and expands query inheritance.
  JavaScript and Ruby local-name handling is approximate.

## Publishing

After a clean build and passing tests, run `contrib/rootshell/release.sh v0.1.0`
with the intended version. Review the generated package manifest and
`build/rootshell/dist/SHA256SUMS`. Commit the manifest and the complete generated
`Sources/NeovimRuntime/NvimRuntime` tree (including ignored files with
`git add -f Sources/NeovimRuntime/NvimRuntime`), then publish the
four files in that directory against the exact release commit. Verify the
downloaded archives before updating the app. Upstream uses its own version
tags. Push only the fork branch and the specific fork release ref.
