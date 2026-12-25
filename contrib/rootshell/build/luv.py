"""Tie luv workers to the editor that started them. See src/rs_internal.h."""

from pathlib import Path


def edit(name, *pairs):
    path = Path(name)
    text = path.read_text()
    for old, new in pairs:
        if text.count(old) != 1:
            raise ValueError(f"expected one match in {name}: {old}")
        text = text.replace(old, new)
    path.write_text(text)


edit(
    "private.h",
    (
        '#include "luv.h"\n',
        '#include "luv.h"\n#include "rs_internal.h"\n'
        "int rs_discard_callback(lua_State* L, int nargs, int nresult, int flags);\n",
    ),
)
edit(
    "thread.c",
    ("  uv_async_t notify;\n", "  uv_async_t notify;\n  RSLaunch *launch;\n"),
    (
        "  luv_thread_t* thd = (luv_thread_t*)varg;\n",
        "  luv_thread_t* thd = (luv_thread_t*)varg;\n  rs_enter(thd->launch);\n",
    ),
    (
        "  uv_async_send(&thd->notify);\n  release_vm_cb(L);\n",
        # The editor joins this thread on notification. Closing the VM can take a while.
        "  release_vm_cb(L);\n  uv_async_send(&thd->notify);\n  rs_leave();\n",
    ),
    (
        "  ret = uv_thread_create_ex(&thread->handle, &options, luv_thread_cb, thread);\n",
        "  thread->launch = rs_launch();\n"
        "  ret = thread->launch\n"
        "    ? uv_thread_create_ex(&thread->handle, &options, luv_thread_cb, thread) : UV_ENOTSUP;\n",
    ),
    (
        "  if (ret < 0) {\n    uv_close((uv_handle_t*)&thread->notify",
        "  if (ret < 0) {\n    rs_cancel(thread->launch);\n    thread->launch = NULL;\n    uv_close((uv_handle_t*)&thread->notify",
    ),
    (
        "  luaL_unref(thread->L, LUA_REGISTRYINDEX, thread->ref);\n",
        "  if (thread->launch) rs_done();\n  luaL_unref(thread->L, LUA_REGISTRYINDEX, thread->ref);\n",
    ),
)

# A state that is closing runs no more Lua code. Its loop still has to finish.
edit(
    "luv.c",
    (
        "  if (loop==NULL)\n    return 0;\n",
        "  if (loop==NULL)\n    return 0;\n  ctx->cb_pcall = rs_discard_callback;\n",
    ),
)
with Path("luv.c").open("a") as f:
    f.write("""
typedef struct { lua_State* L; bool keep_async; } rs_close_t;

// As luv_walk_cb, but scripts can replace uv.walk.
static void rs_close_cb(uv_handle_t* handle, void* arg) {
  rs_close_t* c = arg;
  lua_rawgetp(c->L, -1, handle->data);
  bool ours = !lua_isnil(c->L, -1);
  lua_pop(c->L, 1);
  if (ours && !uv_is_closing(handle) && !(c->keep_async && handle->type == UV_ASYNC))
    uv_close(handle, luv_close_cb);
}

void rs_close_handles(lua_State* L, bool keep_async) {
  rs_close_t c = { L, keep_async };
  lua_getfield(L, LUA_REGISTRYINDEX, luv_handle_key);
  uv_walk(luv_loop(L), rs_close_cb, &c);
  lua_pop(L, 1);
}
""")
# Nobody will receive a file that opens after that.
edit(
    "fs.c",
    (
        "  if (data == NULL) return;\n  lua_State* L = data->ctx->L;\n\n  int nargs = push_fs_result(L, req);\n",
        "  if (data == NULL) return;\n  lua_State* L = data->ctx->L;\n\n"
        "  if (data->ctx->cb_pcall == rs_discard_callback && req->result >= 0\n"
        "      && (req->fs_type == UV_FS_OPEN || req->fs_type == UV_FS_MKSTEMP)) {\n"
        "    close(req->result);\n  }\n"
        "  int nargs = push_fs_result(L, req);\n",
    ),
)

path = Path("work.c")
text = path.read_text()


def replace_between(start, end, new):
    global text
    i = text.index(start)
    text = text[:i] + new + text[text.index(end, i) :]


# The pool outlives an editor and serves several at once. Keep one VM for each
# editor and thread, owned by the editor, instead of one for each thread.
replace_between(
    "static lua_State* luv_work_acquire_vm(",
    "static int luv_work_cleanup(",
    """static lua_State* luv_work_acquire_vm(luv_work_vms_t* vms)
{
  uv_thread_t self = uv_thread_self();
  lua_State* L = NULL;
  uv_mutex_lock(&vms->vm_mutex);
  for (unsigned int i = 0; i < vms->idx_vms && !L; i++) {
    if (uv_thread_equal(&vms->vms[i].thread, &self)) L = vms->vms[i].L;
  }
  uv_mutex_unlock(&vms->vm_mutex);
  if (L) return L;

  L = acquire_vm_cb();
  lua_pushboolean(L, 1);
  lua_setglobal(L, "_THREAD");

  uv_mutex_lock(&vms->vm_mutex);
  if (vms->idx_vms == vms->nvms) {
    luv_work_vm_t* grown = realloc(vms->vms, sizeof(*grown) * vms->nvms * 2);
    if (!grown) abort();
    vms->vms = grown;
    vms->nvms *= 2;
  }
  vms->vms[vms->idx_vms++] = (luv_work_vm_t){ L, self };
  uv_mutex_unlock(&vms->vm_mutex);
  return L;
}

""",
)
replace_between("static uv_once_t once_vmkey", "#if LUV_UV_VERSION_GEQ", "")
replace_between("static void luv_key_init_once(", "static void luv_work_init(", "")
path.write_text(text)
edit(
    "work.c",
    (
        "typedef struct {\n  lua_State** vms;\n",
        "typedef struct {\n  lua_State* L;\n  uv_thread_t thread;\n} luv_work_vm_t;\n\n"
        "typedef struct {\n  luv_work_vm_t* vms;\n",
    ),
    ("  luv_work_ctx_t* ctx;\n\n  luv_thread_arg_t args;", "  luv_work_ctx_t* ctx;\n  RSLaunch* launch;\n\n  luv_thread_arg_t args;"),
    ("i < vms->nvms && vms->vms[i]; i++)", "i < vms->idx_vms; i++)"),
    ("release_vm_cb(vms->vms[i]);", "release_vm_cb(vms->vms[i].L);"),
    ("(lua_State**)calloc(nvms, sizeof(lua_State*))", "(luv_work_vm_t*)calloc(nvms, sizeof(luv_work_vm_t))"),
    ("\n\n  uv_once(&once_vmkey, luv_key_init_once);\n", "\n"),
    (
        "  lua_State *L = luv_work_acquire_vm(work->ctx->vms);\n",
        "  rs_enter(work->launch);\n  lua_State *L = luv_work_acquire_vm(work->ctx->vms);\n",
    ),
    (
        "    luv_thread_arg_clear(L, &work->args, LUVF_THREAD_SIDE_CHILD);\n  }\n}\n\nstatic void luv_after_work_cb",
        "    luv_thread_arg_clear(L, &work->args, LUVF_THREAD_SIDE_CHILD);\n  }\n  rs_leave();\n}\n\nstatic void luv_after_work_cb",
    ),
    ("  (void)status;\n", "  (void)status;\n  rs_done();\n"),
    (
        "  ret = uv_queue_work(luv_loop(L), &work->work, luv_work_cb_wrapper, luv_after_work_cb);\n  if (ret < 0) {\n",
        "  work->launch = rs_launch();\n"
        "  ret = work->launch\n"
        "    ? uv_queue_work(luv_loop(L), &work->work, luv_work_cb_wrapper, luv_after_work_cb) : UV_ENOTSUP;\n"
        "  if (ret < 0) {\n    rs_cancel(work->launch);\n",
    ),
)
