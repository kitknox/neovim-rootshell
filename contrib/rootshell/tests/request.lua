-- Quit during requests that only end when the host uses the pipes.
local uv = vim.uv
local home = vim.env.HOME
local function forbidden(name)
  return function() assert(io.open(home .. '/forbidden-' .. name, 'w')):close() end
end
local fd = assert(uv.fs_open(home .. '/pipe', 'r+', 0))
assert(uv.fs_read(fd, 1, forbidden('read')))
do
  -- Nobody is left to close the file, so the host checks that it gets closed.
  -- Only the callback keeps the proxy alive. The read result would then collect it.
  local proxy, callback = newproxy(true), forbidden('open')
  getmetatable(proxy).__gc = forbidden('collected')
  assert(uv.fs_open(home .. '/pipe-open', 'r', 0, function() callback(proxy) end))
end
uv.sleep(200)
collectgarbage('setpause', 0)
collectgarbage('setstepmul', 0)
collectgarbage()  -- From here every allocation collects
