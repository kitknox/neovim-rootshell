local function check()
  local cwd = vim.uv.cwd()
  assert(cwd == vim.env.HOME and os.getenv('HOME') == cwd)
  assert(vim.version().minor == 13)
  local _, _, missing = vim.uv.fs_open('rs-missing-parent/main.shada', 'r', 0)
  assert(missing == 'ENOENT', missing)
  local _, _, denied = vim.uv.fs_open('rs-denied', 'w', 384)
  assert(denied == 'EACCES', denied)
  local temp, name = assert(vim.uv.fs_mkstemp('rs-test-XXXXXX'))
  assert(name:sub(1, #cwd + 1) == cwd .. '/')
  assert(vim.uv.fs_close(temp))
  assert(vim.uv.fs_unlink(name))
  vim.env.RS_EDITOR = cwd
  vim.cmd('cd work')
  assert(vim.uv.cwd() == cwd .. '/work')
  assert(vim.fn.writefile({cwd}, 'test.lua') == 0)
  assert(vim.fn.readfile('test.lua')[1] == cwd)
  assert(vim.fn.system({'example', 'two words'}, 'pipe') == 'result')
  local child = vim.system({'example', 'two words'}):wait(2500)
  assert(child.code == 7 and child.stdout == 'out' and child.stderr == 'err', vim.inspect(child))
  local job = vim.fn.jobstart({'example', 'two words'})
  assert(job > 0)
  assert(vim.fn.jobwait({job}, 2500)[1] == 7)
  local names = vim.treesitter.language._complete()
  assert(#names == 30, #names)
  for _, name in ipairs(names) do
    local parser = vim.treesitter.get_string_parser('test', name)
    assert(#parser:parse() > 0, name)
    assert(vim.treesitter.query.get(name, 'highlights'), name)
  end
  vim.cmd('filetype plugin on')
  local aliases = { sh = 'bash', gitrebase = 'git_rebase', javascriptreact = 'javascript',
                    typescriptreact = 'tsx' }
  for _, lang in ipairs(names) do
    if lang ~= 'comment' and lang ~= 'markdown_inline' and lang ~= 'vim'
        and lang ~= 'vimdoc' and lang ~= 'query' then
      aliases[lang] = lang
    end
  end
  for ft, lang in pairs(aliases) do
    local buf = vim.api.nvim_create_buf(false, true)
    vim.api.nvim_buf_call(buf, function()
      vim.bo.filetype = ft
      local highlighter = assert(vim.treesitter.highlighter.active[buf], ft)
      assert(highlighter.tree:lang() == lang, ft)
    end)
    vim.api.nvim_buf_delete(buf, { force = true })
  end
  local swift = vim.api.nvim_create_buf(false, true)
  vim.api.nvim_buf_call(swift, function()
    vim.api.nvim_buf_set_lines(swift, 0, -1, false, {
      'func greet() { print("Hello") }', 'let enabled = true', 'let count = 42',
    })
    vim.bo.filetype = 'swift'
    assert(vim.treesitter.highlighter.active[swift])
    vim.treesitter.get_parser(swift):parse()
    local function expect(row, col, scope)
      for _, match in ipairs(vim.treesitter.get_captures_at_pos(swift, row, col)) do
        if match.capture == scope then return end
      end
      error('missing Swift capture ' .. scope)
    end
    expect(0, 0, 'keyword.function')
    expect(0, 5, 'function.method')
    expect(0, 22, 'string')
    expect(1, 14, 'boolean')
    expect(2, 12, 'number')
    vim.cmd(vim.b.undo_ftplugin)
    assert(not vim.treesitter.highlighter.active[swift])
  end)
  vim.api.nvim_buf_delete(swift, { force = true })
  vim.cmd('filetype plugin off')
  local reply
  local client = assert(vim.lsp.rpc.rootshell('lua', cwd, {}))
  assert(client.request('check', {}, function(err, result)
    assert(not err)
    reply = result
  end))
  assert(vim.wait(2000, function() return reply == 'ok' end), 'RPC timed out')
  client.terminate()
  vim.env.ROOTSHELL_DEVTOOLS = '1'
  vim.cmd('runtime plugin/rootshell.lua')
  local work = cwd .. '/work'
  vim.fn.mkdir(work .. '/.git', 'p')
  vim.fn.mkdir(work .. '/app/pkg', 'p')
  vim.fn.writefile({'module local.test/app'}, work .. '/app/go.mod')
  vim.cmd('cd app/pkg')
  local config = vim.lsp.config.rootshell_go
  local buf = vim.api.nvim_create_buf(false, true)
  vim.bo[buf].buftype = ''
  vim.api.nvim_buf_set_name(buf, work .. '/app/pkg/config.go')
  local project
  config.root_dir(buf, function(root) project = root end)
  assert(project == work .. '/app', project)
  local rpc = vim.lsp.rpc.rootshell
  vim.lsp.rpc.rootshell = function(name, workspace)
    assert(name == 'go' and workspace == work, workspace)
    return true
  end
  assert(config.cmd({}, {root_dir = project}))
  vim.lsp.rpc.rootshell = rpc
  vim.api.nvim_buf_delete(buf, {force = true})
  assert(vim.env.RS_EDITOR == cwd)
end
local ok, err = xpcall(check, debug.traceback)
if not ok then
  print(err)
  vim.cmd('cq')
end
