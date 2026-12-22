from pathlib import Path
import sys

runtime = Path(sys.argv[1])
# iOS container paths can exceed NAME_MAX when escaped into a single filename.
loader = runtime / "lua/vim/loader.lua"
text = loader.read_text()
key = "  local ret = ('%s/%s'):format(M.path, uri_encode(name, 'rfc2396'))"
assert text.count(key) == 1 or "local encoded = uri_encode(name" in text
# Async picker callbacks cannot call vim.fn.sha256. Load uncached there.
entry = "local function loadfile_cached(filename, mode, env)"
assert text.count(entry) == 1
if "if vim.in_fast_event() then return _loadfile" not in text:
    text = text.replace(
        entry, entry + "\n  if vim.in_fast_event() then return _loadfile(filename, mode, env) end"
    )
loader.write_text(
    text.replace(
        key,
        """  local encoded = uri_encode(name, 'rfc2396')
  if #encoded > 250 then
    return M.path .. '/' .. vim.fn.sha256(name) .. '.luac'
  end
  local ret = ('%s/%s'):format(M.path, encoded)""",
    )
)

# The upstream starter prepends its own lazy.nvim before any plugins run.
# Resolve only that module at the normal runtime loader entry point.
packages = runtime / "lua/vim/_init_packages.lua"
text = packages.read_text()
key = "    local f, err = loadfile(found[1])"
if "vim.rootshell_lazy" not in text:
    assert text.count(key) == 1
    packages.write_text(
        text.replace(
            key,
            """    if name == 'lazy' then
      local adapter = require('vim.rootshell_lazy')(found[1])
      if adapter then return adapter end
    end
"""
            + key,
        )
    )
