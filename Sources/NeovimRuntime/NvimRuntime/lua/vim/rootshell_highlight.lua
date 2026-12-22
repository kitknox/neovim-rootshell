return function(lang)
  if vim.g.rootshell_treesitter == false or vim.b.bigfile
      or vim.treesitter.highlighter.active[vim.api.nvim_get_current_buf()] then
    return
  end
  local ft = vim.bo.filetype
  if vim.treesitter.language.get_lang(ft) == ft and ft ~= lang then
    vim.treesitter.language.register(lang, ft)
  end
  if vim.treesitter.language.get_lang(ft) ~= lang then return end
  if vim.treesitter.query.get(lang, 'highlights') then
    vim.treesitter.start()
    vim.b.undo_ftplugin = (vim.b.undo_ftplugin or '') .. '\n call v:lua.vim.treesitter.stop()'
  end
end
