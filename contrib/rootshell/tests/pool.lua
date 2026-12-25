-- As closing.lua, for a pool job. The editor owns and closes its Lua state.
local home = vim.env.HOME
local function worker(dir, name)
  local function forbidden(what)
    return function() assert(io.open(dir .. '/forbidden-' .. what .. name, 'w')):close() end
  end
  rs_finalizer = newproxy(true)
  getmetatable(rs_finalizer).__gc = forbidden('finalizer-')
  assert(vim.uv.fs_open(dir .. '/pipe-' .. name, 'r', 0, forbidden('open-')))
end
local done = false
assert(vim.uv.new_work(worker, function() done = true end):queue(home, 'pool'))
assert(vim.wait(2000, function() return done end))
