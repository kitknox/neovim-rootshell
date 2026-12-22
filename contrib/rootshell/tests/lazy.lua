local home = vim.env.HOME
local ok, err = xpcall(function()
  assert(jit and jit.version and not jit.status())
  assert(not pcall(require, 'ffi'))
  assert(vim.fn.stdpath('config') == home .. '/.config/nvim')
  vim.opt.rtp:prepend(home .. '/lazy.nvim')
  require('lazy').setup({
    { dir = home .. '/example', lazy = false, config = function()
      vim.g.rs_test = require('example').value
    end },
  }, {
    install = { missing = false },
    checker = { enabled = false },
    change_detection = { enabled = false },
    rocks = { enabled = false },
    pkg = { enabled = false },
  })
  assert(vim.g.rs_test == 42)
  local dir = home .. '/' .. string.rep('abcdef/', 34) .. 'module'
  vim.fn.mkdir(dir, 'p')
  local file = dir .. '/test.lua'
  vim.fn.writefile({'return 123'}, file)
  assert(assert(loadfile(file))() == 123)
  assert(vim.uv.fs_stat(vim.loader.path .. '/' .. vim.fn.sha256(file) .. '.luac'))
  -- Snacks pickers also load modules from luv callbacks.
  local completed, fast_ok, fast_result
  local timer = assert(vim.uv.new_timer())
  timer:start(0, 0, function()
    timer:close()
    fast_ok, fast_result = pcall(function()
      assert(vim.in_fast_event())
      return assert(loadfile(file))()
    end)
    completed = true
  end)
  assert(vim.wait(2000, function() return completed end))
  assert(fast_ok and fast_result == 123, fast_result)
  assert(require('lazy').stats().loaded > 0)
  assert(require('lazy.stats').cputime() >= 0)
  vim.fn.writefile({jit.version, 'plugin loaded'}, home .. '/lazy-ok')
end, debug.traceback)
if not ok then
  vim.fn.writefile({err}, home .. '/lazy-error')
end
