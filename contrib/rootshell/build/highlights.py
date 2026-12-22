"""Package Helix highlights for shared grammars missing Neovim queries."""

import re

SCOPES = {
    "variable.other.member": "variable.member",
    "variable.other.member.private": "variable.member",
    "constant.builtin.boolean": "boolean",
    "constant.numeric": "number",
    "constant.numeric.integer": "number",
    "constant.numeric.float": "number.float",
    "constant.character": "character",
    "constant.character.escape": "string.escape",
    "keyword.control.conditional": "keyword.conditional",
    "keyword.control.exception": "keyword.exception",
    "keyword.control.import": "keyword.import",
    "keyword.control.repeat": "keyword.repeat",
    "keyword.control.return": "keyword.return",
    "keyword.storage.type": "keyword.type",
    "keyword.storage.modifier": "keyword.modifier",
    "comment.block.documentation": "comment.documentation",
    "comment.line.documentation": "comment.documentation",
    "namespace": "module",
    "markup.bold": "markup.strong",
    "special": "punctuation.special",
    "info": "comment.note",
    "hint": "comment.todo",
    "warning": "comment.warning",
    "error": "comment.error",
}


def translate(queries, name):
    text = (queries / name / "highlights.scm").read_text()
    # Expand Helix-only query parents without registering phantom parsers.
    text = re.sub(
        r"^; inherits: (.+)$",
        lambda m: "\n".join(translate(queries, p.strip()) for p in m[1].split(",")),
        text,
        flags=re.M,
    )
    # Neovim has no local-variable predicate. Keep the JS builtin name
    # filters and avoid treating every bare Ruby identifier as a method.
    text = text.replace(
        "((identifier) @function.method\n (#is-not? local))", "(identifier) @variable"
    )
    text = text.replace("(#is-not? local)", "")
    return re.sub(r'(?<!")@([\w.]+)', lambda m: "@" + SCOPES.get(m[1], m[1]), text)


def install(runtime, queries, names):
    sources = {"gitcommit": "git-commit", "git_rebase": "git-rebase"}
    aliases = {
        "bash": ["sh"],
        "git_rebase": ["gitrebase"],
        "javascript": ["javascriptreact"],
        "tsx": ["typescriptreact"],
    }
    for lang in names:
        target = runtime / "queries" / lang / "highlights.scm"
        if not target.exists():
            target.parent.mkdir(exist_ok=True, parents=True)
            target.write_text(translate(queries, sources.get(lang, lang)))
        # Neovim already starts Lua and Markdown. Inline Markdown and
        # comments are injected languages, not standalone filetypes.
        if lang in ("lua", "markdown", "markdown_inline", "comment"):
            continue
        for ft in [lang, *aliases.get(lang, [])]:
            (runtime / "ftplugin" / f"{ft}_rootshell.lua").write_text(
                f"if vim.bo.filetype == '{ft}' then require('vim.rootshell_highlight')('{lang}') end\n"
            )
