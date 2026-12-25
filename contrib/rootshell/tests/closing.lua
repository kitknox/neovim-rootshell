-- A worker that returns at once but whose Lua state is slow to close, as its
-- request only ends when the host opens the pipe.
local home = vim.env.HOME
local function worker(dir, name)
  local function forbidden(what)
    return function() assert(io.open(dir .. '/forbidden-' .. what .. name, 'w')):close() end
  end
  rs_finalizer = newproxy(true)
  getmetatable(rs_finalizer).__gc = forbidden('finalizer-')
  assert(vim.uv.fs_open(dir .. '/pipe-' .. name, 'r', 0, forbidden('open-')))
end
assert(vim.uv.new_thread(worker, home, 'thread'))
vim.uv.sleep(200)
