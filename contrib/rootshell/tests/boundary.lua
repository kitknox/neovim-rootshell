-- A worker that finishes just as the editor stops waiting for it. The check
-- callback holds the loop across the two second limit, so the notification is
-- first seen while the loop closes.
local uv = vim.uv
local start = uv.hrtime()
local async = assert(uv.new_async(function() end))
assert(uv.new_thread(function(_) vim.uv.sleep(2200) end, async))
local check = assert(uv.new_check())
check:start(function()
  if uv.hrtime() - start > 1.7e9 then
    check:stop()
    uv.sleep(1000)
  end
end)
