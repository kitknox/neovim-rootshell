"""Adapt a private copy of libuv before building it for the app."""

from pathlib import Path
import re

core = Path("src/unix/core.c")
s = core.read_text()
s = s.replace(
    "int uv_cwd(",
    """#include "rs_internal.h"
#undef environ
#define environ rs_environ()
#define getenv rs_getenv
#define setenv rs_setenv
#define unsetenv rs_unsetenv
#define chdir rs_chdir
#define getcwd rs_getcwd
int uv_cwd(""",
)
core.write_text(s)
fs = Path("src/unix/fs.c")
s = fs.read_text().replace("#define PATH ", '#include "rs_internal.h"\n#define PATH ', 1)
for macro in ["PATH", "PATH2"]:
    i = s.index("#define " + macro + " ")
    j = s.index("  do {", i)
    code = "  char rs_one[PATH_MAX];\n"
    if macro == "PATH2":
        code += """  char rs_two[PATH_MAX];
  if (!(new_path = rs_path(new_path, rs_two))) return (req->result = UV__ERR(errno));
  if (req->fs_type != UV_FS_SYMLINK)
"""
    code += "  if (!(path = rs_path(path, rs_one))) return (req->result = UV__ERR(errno));\n"
    s = s[:j] + code.replace("\n", " " + chr(92) + "\n") + s[j:]
# Resolved relative names live on the stack. Keep the request valid until
# uv_fs_req_cleanup even for synchronous callers inspecting req->path.
i, j = s.index("#define PATH "), s.index("#define POST ")
macros = s[i:j]
assert macros.count("if (cb == NULL)") == 2
s = s[:i] + macros.replace("if (cb == NULL)", "if (0)") + s[j:]
i = s.index("  /* Only necessary for asynchronous requests", s.index("void uv_fs_req_cleanup("))
j = s.index("    uv__free((void*) req->path);", i)
s = s[:i] + "  if (req->path != NULL)\n" + s[j:]
assert s.count("req->path = uv__strdup(tpl);") == 2
s = s.replace(
    "req->path = uv__strdup(tpl);",
    """char rs_template[PATH_MAX];
  if (!(tpl = rs_path(tpl, rs_template))) return (req->result = UV__ERR(errno));
  req->path = uv__strdup(tpl);""",
)
fs.write_text(s)
proc = Path("src/unix/process.c")
s = proc.read_text()
for name in ["uv_spawn", "uv_kill"]:
    i = s.index("{", s.index("\nint " + name + "("))
    call = "job_spawn(loop, process, options)" if name == "uv_spawn" else "job_kill(pid, signum)"
    s = s[:i] + "{ return " + call + "; }" + s[s.index("\n}", i) + 2 :]
s = s.replace("\nint uv_spawn(", '\n#include "jobs.h"\nint uv_spawn(')
s = s.replace(
    "void uv__process_close(uv_process_t* handle) {",
    "void uv__process_close(uv_process_t* handle) {\n  job_detach(handle, true);",
)
proc.write_text(s)
