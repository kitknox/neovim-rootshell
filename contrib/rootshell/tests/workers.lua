-- Lua workers run on their own threads. They must see the editor that
-- started them, including while another editor runs in the same process.
local uv = vim.uv
local home = vim.env.HOME

local function check()
  -- Finalizers still run while the editor does.
  local collected = false
  getmetatable(newproxy(true)).__gc = function() collected = true end
  collectgarbage()
  collectgarbage()
  assert(collected)

  vim.cmd.cd(home)
  vim.fn.mkdir(home .. '/rtp/lua', 'p')
  vim.fn.writefile({ 'return { value = 42 }' }, home .. '/rtp/lua/rs_worker.lua')
  -- No lookup here. Starting a worker must pick up the new path by itself.
  vim.opt.rtp:prepend(home .. '/rtp')

  local replies = {}
  for i = 1, 4 do
    local async
    async = assert(uv.new_async(function(reply)
      replies[#replies + 1] = reply
      async:close()
    end))
    assert(uv.new_thread(function(reply, dir, index)
      local ok, err = pcall(function()
        assert(require('rs_worker').value == 42)
        assert(os.getenv('HOME') == dir and vim.uv.os_getenv('HOME') == dir)
        assert(vim.uv.cwd() == dir, vim.uv.cwd())
        assert(vim.uv.fs_stat('workers.lua'))
        local _, _, denied = vim.uv.fs_open('rs-denied', 'w', 384)
        assert(denied == 'EACCES', denied)
        assert(not pcall(os.exit, 3))
        assert(not pcall(os.exit, 3, true))
        -- Worker streams go nowhere, as the host's can close first.
        assert(io.stdout:write('discarded') and io.stderr:write('discarded'))
        local nested, _, code = vim.uv.new_thread(function() end)
        assert(not nested and code == 'ENOTSUP', code)
        print('worker print ' .. index)
      end)
      reply:send(ok and 'ok' or tostring(err))
    end, async, home, i))
  end
  assert(vim.wait(5000, function() return #replies == 4 end), 'workers timed out')
  for _, reply in ipairs(replies) do assert(reply == 'ok', reply) end

  assert(uv.new_thread(function() error('worker failure') end))
  local function messages() return vim.api.nvim_exec2('messages', { output = true }).output end
  assert(vim.wait(5000, function()
    local text = messages()
    for i = 1, 4 do
      if not text:find('worker print ' .. i, 1, true) then return false end
    end
    return text:find('worker failure', 1, true) ~= nil
  end), messages())

  vim.fn.mkdir(home .. '/rtp-pool/lua', 'p')
  vim.fn.writefile({ 'return { value = 42 }' }, home .. '/rtp-pool/lua/rs_pool.lua')
  vim.opt.rtp:prepend(home .. '/rtp-pool')
  local results = {}
  local work = uv.new_work(function(n)
    vim.uv.sleep(5)
    return require('rs_pool').value + n, os.getenv('HOME')
  end, function(value, dir)
    results[#results + 1] = { value, dir }
  end)
  for i = 1, 16 do assert(work:queue(i)) end
  assert(vim.wait(5000, function() return #results == 16 end), 'pool timed out')
  local sum = 0
  for _, result in ipairs(results) do
    assert(result[2] == home, result[2])
    sum = sum + result[1]
  end
  assert(sum == 16 * 42 + 136, sum)
end

local ok, err = xpcall(check, debug.traceback)
vim.fn.writefile({ ok and 'ok' or err }, home .. '/workers')
if not ok then vim.cmd('cq') end
