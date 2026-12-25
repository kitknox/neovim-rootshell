-- Quit while workers and a file read are still busy. The caller must get its
-- result without waiting, and close its streams. The rest finishes safely.
local uv = vim.uv
local home = vim.env.HOME

-- Errors after exit have nowhere to go, so leave a file behind instead.
local function forbidden(name)
  return function() assert(io.open(home .. '/forbidden-' .. name, 'w')):close() end
end

local sem = assert(uv.new_sem(0))
local async = assert(uv.new_async(forbidden('async')))
assert(uv.new_thread(function(signal, reply)
  vim.uv.sleep(3500)
  io.stdout:write('late')
  io.stderr:write('late')
  print('late')
  reply:send('late')
  signal:post()
end, sem, async))
assert(uv.new_work(function(signal, path)
  signal:wait()
  local fd = assert(vim.uv.fs_open(path, 'w', 384))
  vim.uv.fs_write(fd, 'done')
  vim.uv.fs_close(fd)
end, forbidden('work')):queue(sem, home .. '/linger'))

-- As on the desktop, scripts do not see the editor's Lua state close.
rs_finalizer = newproxy(true)
getmetatable(rs_finalizer).__gc = forbidden('finalizer')
uv.walk = forbidden('walk')
-- Native objects are still released, which flushes this.
rs_file = assert(io.open(home .. '/flushed', 'w'))
rs_file:write('done')
uv.sleep(200)
