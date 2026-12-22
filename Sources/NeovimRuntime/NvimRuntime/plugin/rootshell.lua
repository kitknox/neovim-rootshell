-- Keep user configuration authoritative. Opening a project never installs a tool.
vim.g.rootshell = true
if vim.g.rootshell_lsp == false or vim.env.ROOTSHELL_DEVTOOLS ~= '1' then
  return
end

local services = {
  llvm = { 'c', 'cpp' },
  typescript = { 'javascript', 'typescript', 'typescriptreact', 'javascriptreact' },
  shell = { 'sh', 'bash', 'zsh' },
  json = { 'json', 'jsonc' },
}
for _, name in ipairs({ 'rust', 'go', 'python', 'swift', 'zig', 'ruby', 'lua', 'html', 'css', 'yaml', 'toml' }) do
  services[name] = { name }
end

-- Match Helix's host boundary. A module may use replace ../sibling
-- even when the LSP project itself is rooted at go.mod.
local function marker(dir, names)
  for _, name in ipairs(names) do
    if vim.uv.fs_stat(vim.fs.joinpath(dir, name)) then
      return true
    end
  end
end

local function go_workspace(dir)
  local cwd = vim.uv.cwd()
  if not cwd then return dir end
  local boundary = cwd
  local parent = cwd
  while parent and parent ~= '/' do
    if marker(parent, { '.git', '.svn', '.jj', '.helix' }) then
      boundary = parent
      break
    end
    if parent == vim.env.HOME then break end
    parent = vim.fs.dirname(parent)
  end
  if dir == boundary or vim.startswith(dir, boundary .. '/') then
    return boundary
  end
  return dir
end

for name, filetypes in pairs(services) do
  local id = 'rootshell_' .. name
  vim.lsp.config(id, {
    filetypes = filetypes,
    root_dir = function(buf, start)
      local path = vim.api.nvim_buf_get_name(buf)
      if path ~= '' and vim.bo[buf].buftype == '' then
        local dir = vim.fs.dirname(path)
        if name == 'go' then
          local boundary = go_workspace(dir)
          local project = dir
          while project ~= boundary and not marker(project, { 'go.work', 'go.mod' }) do
            project = vim.fs.dirname(project)
          end
          start(project)
        else
          start(dir)
        end
      end
    end,
    cmd = function(dispatchers, config)
      local workspace = name == 'go' and go_workspace(config.root_dir) or config.root_dir
      return vim.lsp.rpc.rootshell(name, workspace, dispatchers)
    end,
  })
  vim.lsp.enable(id)
end
