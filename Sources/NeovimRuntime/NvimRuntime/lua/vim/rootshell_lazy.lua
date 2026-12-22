-- Adapter for upstream lazy.nvim on interpreter-only iOS. Leave the checkout
-- intact, including its Git index, and never claim that FFI is available.
local function source(path)
  local f = assert(io.open(path, 'rb'))
  local contents = f:read('*a')
  f:close()
  return contents
end

local function ios_defaults(opts)
  opts.git = opts.git or {}
  opts.git.filter = false
  opts.concurrency = opts.concurrency or 2
  opts.rocks = vim.tbl_extend('force', { enabled = false }, opts.rocks or {})
  if type(opts.spec) ~= 'table' then return end
  for i, spec in ipairs(opts.spec) do
    if type(spec) == 'table' and spec.import == 'lazyvim.plugins' then
      -- Snacks probes FFI for every visible fold sign. On iOS each miss
      -- scans runtimepath again. Keep native numbers and signs, and let
      -- config/options.lua override this after LazyVim loads its defaults.
      vim.api.nvim_create_autocmd('User', {
        pattern = 'LazyVimOptionsDefaults',
        once = true,
        callback = function()
          if vim.o.statuscolumn == '%!v:lua.LazyVim.statuscolumn()' then
            vim.o.statuscolumn = ''
          end
        end,
      })
      -- Override desktop providers in the base distribution only. Later
      -- user imports still have the last word on individual plugin specs.
      local mobile = {
        { 'folke/snacks.nvim', opts = { picker = { sources = {
          explorer = { watch = false, git_status = false }, files = { cmd = 'rg' },
        } } } },
      }
      for _, repo in ipairs({
        'mason-org/mason.nvim', 'mason-org/mason-lspconfig.nvim', 'neovim/nvim-lspconfig',
        'nvim-treesitter/nvim-treesitter', 'nvim-treesitter/nvim-treesitter-textobjects',
        'folke/flash.nvim', 'folke/noice.nvim', 'windwp/nvim-ts-autotag', 'saghen/blink.cmp', 'saghen/blink.compat',
        'stevearc/conform.nvim', 'mfussenegger/nvim-lint',
      }) do
        table.insert(mobile, { repo, enabled = false })
      end
      table.insert(opts.spec, i + 1, mobile)
      break
    end
  end
end

return function(path)
  local dir = path:match('^(.*/lua/lazy/)init%.lua$')
  if not dir or vim.g.rootshell_lazy_compat == false or not jit then return end
  local code, n = source(path):gsub('pcall%(require, "ffi"%) and jit and jit.version', 'jit and jit.version', 1)
  if n == 0 then return end
  local stats = dir .. 'stats.lua'
  local timer, changed = source(stats):gsub('local ffi = require%("ffi"%)', 'local ffi = nil', 1)
  if changed == 0 or not timer:find('local function fallback()', 1, true) then return end
  local init = assert(loadstring(code, '@' .. path))
  return function(...)
    package.preload['lazy.stats'] = assert(loadstring(timer, '@' .. stats))
    local lazy = init(...)
    local setup = lazy.setup
    function lazy.setup(spec, opts)
      if type(spec) == 'table' and spec.spec then
        ios_defaults(spec)
      else
        opts = opts or {}
        ios_defaults(opts)
      end
      return setup(spec, opts)
    end
    return lazy
  end
end
