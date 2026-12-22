"""Install the pinned runtime, generated help tags and static parser manifest."""

from pathlib import Path
import re
import shutil
import sys

import highlights

source, runtime, registry, queries = (Path(p).resolve() for p in sys.argv[1:])
native = Path(__file__).resolve().parents[1] / "runtime"
if runtime.exists():
    shutil.rmtree(runtime)
shutil.copytree(
    source / "runtime",
    runtime,
    ignore=shutil.ignore_patterns(
        "*.zig", "CMakeLists.txt", "*.ico", "*.rc", "*.desktop", "*.appdata.xml", "parser"
    ),
)
for pattern in ("**/tags", "syntax/vim/generated.vim"):
    for file in (source / "build/runtime").glob(pattern):
        dest = runtime / file.relative_to(source / "build/runtime")
        dest.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(file, dest)
shutil.copyfile(native / "diff.scm", runtime / "queries/diff/highlights.scm")
# Runtime discovery uses parser/<name>.*. Only names are consumed by the
# static loader. Never package a second copy of Helix's parser binaries.
names = re.findall(r"\bX\((\w+)\)", registry.read_text())
assert len(set(names)) == len(names) == 27
highlights.install(runtime, queries, names)
shutil.copyfile(native / "rootshell_highlight.lua", runtime / "lua/vim/rootshell_highlight.lua")
(runtime / "parser").mkdir()
for name in names + ["vim", "vimdoc", "query"]:
    (runtime / "parser" / f"{name}.builtin").write_text(name + "\n")
rpc = runtime / "lua/vim/lsp/rpc.lua"
text = rpc.read_text()
assert text.endswith("return M\n")
rpc.write_text(
    text[: -len("return M\n")]
    + """
-- The host owns the server endpoint. Adopt the client endpoint into luv
-- and keep Neovim's framing, dispatchers, request IDs and shutdown logic.
function M.rootshell(name, workspace, dispatchers)
  local pipe = assert(vim.uv.new_pipe(false))
  local fd = vim._rootshell_lsp(name, workspace)
  if not fd then
    pipe:close()
    return nil
  end
  local ok, err = pipe:open(fd)
  if not ok then
    vim.uv.fs_close(fd)
    pipe:close()
    error(err)
  end
  local transport = net_transport.TransportConnect.new(name, nil, vim.lsp.log._self)
  function transport:listen(on_read, on_exit)
    self.handle, self.on_exit, self.connected = pipe, on_exit, true
    assert(pipe:read_start(on_read))
  end
  return Client.new(merge_dispatchers(dispatchers), transport, message_decoder, format_message_with_content_length)
end

return M
"""
)
shutil.copyfile(native / "rootshell.lua", runtime / "plugin/rootshell.lua")
shutil.copyfile(native / "rootshell_lazy.lua", runtime / "lua/vim/rootshell_lazy.lua")
