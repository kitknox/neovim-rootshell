# Neovim for rootshell

This fork builds [Neovim 0.13.0](https://github.com/neovim/neovim/tree/v0.13.0)
for the rootshell local shell on iOS and iPadOS. It runs the Neovim TUI in
the app's existing Ghostty terminal. Each invocation gets its own editor
state, working directory, environment, terminal dimensions and I/O streams.

The host provides shell commands, sandbox path checks, language server
connections and the 27 grammar constructors shared with
[HelixKit](https://github.com/kitknox/helix-rootshell). LuaJIT runs with
JIT and FFI disabled. Use trusted configurations and plugins. This in-process
editor does not isolate untrusted code from the app.

## Using a release

[Releases](https://github.com/kitknox/neovim-rootshell/releases) include
`nvim.xcframework.zip` (arm64 iOS 18+ and arm64 iOS Simulator),
`NvimRuntime.zip`, checksums and notices. Use both archives from the same
release. The Swift package exposes the binary alone. Embed the matching
`NvimRuntime` directory as a resource and provide the callbacks described in
[rootshell.h](contrib/rootshell/src/rootshell.h).

## Development

The [port guide](contrib/rootshell/README.md) covers dependencies, building
and simulator tests. The port lives under `contrib/rootshell`. It applies
its changes to a staged upstream tree, leaving the original editor sources
available for comparison.

For desktop Neovim, documentation and upstream contributions, see
[neovim/neovim](https://github.com/neovim/neovim). This is an independent
distribution. Neovim and Vim attribution and licensing are preserved in
[LICENSE.txt](LICENSE.txt). Release notices include additional dependencies.
