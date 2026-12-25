#pragma once
#include "rootshell.h"
#include <uv.h>
#include <stdlib.h>
#include <unistd.h>
extern _Thread_local const RSHost *rs_host;
extern _Thread_local int ios_server_rpc_fd;
char **rs_environ(void);
char *rs_getenv(const char *key);
int rs_setenv(const char *key, const char *value, int overwrite);
int rs_unsetenv(const char *key);
int rs_chdir(const char *path);
char *rs_getcwd(char *buf, size_t size);
const char *rs_path(const char *path, char *buf);
_Noreturn void rs_exit(int status);
void rs_watch(uv_loop_t *loop, void (*apply)(void *, int, int, bool), void *data);
void rs_unwatch(void);
int rs_lsp(const char *name, const char *workspace);

// Editor state is thread local. Lua workers (uv.new_thread, uv.queue_work)
// reach the editor that started them through its session.
typedef struct RSLaunch RSLaunch;
RSLaunch *rs_launch(void);          // NULL on a worker or while the editor closes
void rs_cancel(RSLaunch *launch);   // The worker never started.
void rs_done(void);                 // The editor's loop has seen the worker finish.
int rs_pending(void);
void rs_enter(RSLaunch *launch);    // On the worker, before any Lua.
void rs_leave(void);
FILE *rs_stdio(int fd);
void rs_return(int status);         // Let rs_nvim_run return. This thread carries on.
bool rs_returned(void);
void rs_loop_open(void *loop);
void rs_loop_closing(void);
void *rs_loop_lock(void);           // NULL once the loop is closing. Always unlock.
void rs_loop_unlock(void);
void *rs_paths_lock(void);
void rs_paths_unlock(void);
void rs_paths_set(void *paths, void (*release)(void *));
