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
