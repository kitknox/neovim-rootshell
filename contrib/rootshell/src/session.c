#include "rs_internal.h"
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>

extern int nvim_main(int argc, char **argv);
_Thread_local const RSHost *rs_host;
_Thread_local int ios_server_rpc_fd = -1;
static _Thread_local char **env;
static _Thread_local char cwd[PATH_MAX];

char **rs_environ(void) { return env; }

static size_t lookup(const char *key)
{
  size_t n = strlen(key), i = 0;
  while (env && env[i] && (strncmp(env[i], key, n) || env[i][n] != '=')) i++;
  return i;
}

char *rs_getenv(const char *key)
{
  char *entry = env ? env[lookup(key)] : NULL;
  return entry ? entry + strlen(key) + 1 : NULL;
}

int rs_setenv(const char *key, const char *value, int overwrite)
{
  if (!*key || strchr(key, '=')) { errno = EINVAL; return -1; }
  size_t i = lookup(key);
  if (env && env[i] && !overwrite) return 0;
  char *entry;
  if (asprintf(&entry, "%s=%s", key, value) < 0) return -1;
  if (!env || !env[i]) {
    char **next = realloc(env, (i + 2) * sizeof(*env));
    if (!next) { free(entry); return -1; }
    env = next;
    env[i + 1] = NULL;
  } else {
    free(env[i]);
  }
  env[i] = entry;
  return 0;
}

int rs_unsetenv(const char *key)
{
  size_t i = lookup(key);
  if (env && env[i]) {
    free(env[i]);
    do { env[i] = env[i + 1]; } while (env[i++]);
  }
  return 0;
}

const char *rs_path(const char *path, char *buf)
{
  if (!path || !*path) return path;
  if (*path != '/') {
    if (!*cwd || snprintf(buf, PATH_MAX, "%s/%s", cwd, path) >= PATH_MAX) {
      errno = ENAMETOOLONG;
      return NULL;
    }
    path = buf;
  }
  if (rs_host && rs_host->allowed) {
    errno = 0;
    if (rs_host->allowed(path)) return path;
    // A missing parent (e.g. on the first ShaDa read) is not a policy denial.
    if (!errno) errno = EACCES;
    return NULL;
  }
  return path;
}

char *rs_getcwd(char *buf, size_t size)
{
  if (strlcpy(buf, cwd, size) >= size) { errno = ERANGE; return NULL; }
  return buf;
}

int rs_chdir(const char *path)
{
  char tmp[PATH_MAX], full[PATH_MAX];
  struct stat st;
  path = rs_path(path, tmp);
  if (!path || !realpath(path, full) || stat(full, &st)) return -1;
  if (!S_ISDIR(st.st_mode)) { errno = ENOTDIR; return -1; }
  if (access(full, X_OK) || rs_setenv("PWD", full, 1)) return -1;
  strlcpy(cwd, full, sizeof cwd);
  return 0;
}

// Publish only the latest geometry. Only the TUI thread may touch Neovim.
typedef struct Watch {
  struct Watch *next;
  uint64_t id;
  int cols, rows;
  bool theme;
  uv_async_t wake;
  void (*apply)(void *, int, int, bool);
  void *data;
} Watch;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Watch *watches;
static _Thread_local Watch watch;

static void changed(uv_async_t *wake)
{
  pthread_mutex_lock(&lock);
  int cols = watch.cols, rows = watch.rows;
  bool theme = watch.theme;
  watch.theme = false;
  pthread_mutex_unlock(&lock);
  watch.apply(watch.data, cols, rows, theme);
}

void rs_watch(uv_loop_t *loop, void (*apply)(void *, int, int, bool), void *data)
{
  watch.id = rs_host->id;
  watch.apply = apply;
  watch.data = data;
  if (uv_async_init(loop, &watch.wake, changed)) return;
  pthread_mutex_lock(&lock);
  watch.next = watches;
  watches = &watch;
  pthread_mutex_unlock(&lock);
}

void rs_unwatch(void)
{
  pthread_mutex_lock(&lock);
  Watch **p = &watches;
  while (*p && *p != &watch) p = &(*p)->next;
  if (*p) {
    *p = watch.next;
    uv_close((uv_handle_t *)&watch.wake, NULL);
  }
  pthread_mutex_unlock(&lock);
}

void rs_nvim_resize(uint64_t id, int cols, int rows)
{
  if (cols <= 0 || rows <= 0 || cols > 10000 || rows > 10000) return;
  pthread_mutex_lock(&lock);
  for (Watch *w = watches; w; w = w->next) {
    if (w->id != id) continue;
    w->cols = cols;
    w->rows = rows;
    uv_async_send(&w->wake);
  }
  pthread_mutex_unlock(&lock);
}

void rs_nvim_theme_changed(uint64_t id)
{
  pthread_mutex_lock(&lock);
  for (Watch *w = watches; w; w = w->next) {
    if (w->id != id) continue;
    w->theme = true;
    uv_async_send(&w->wake);
  }
  pthread_mutex_unlock(&lock);
}

int rs_lsp(const char *name, const char *workspace)
{
  int fd[2];
  if (!rs_host || !rs_host->start_lsp || socketpair(AF_UNIX, SOCK_STREAM, 0, fd)) return -1;
  if (rs_host->start_lsp(name, workspace, fd[1])) return fd[0];
  close(fd[0]);
  return -1;
}

typedef struct {
  const RSHost *host;
  int argc;
  char **args;
  int rpc;
} Invocation;

static _Thread_local pthread_t server;
static _Thread_local bool has_server;

_Noreturn void rs_exit(int status)
{
  pthread_exit((void *)(intptr_t)status);
}

static void finish(void *arg)
{
  Invocation *inv = arg;
  rs_unwatch();
  if (ios_server_rpc_fd >= 0) close(ios_server_rpc_fd);
  if (has_server) pthread_join(server, NULL);
  if (env) for (char **v = env; *v; v++) free(*v);
  free(env);
  free(inv->args);
  free(inv);
}

static void *invoke(void *arg)
{
  Invocation *inv = arg;
  rs_host = inv->host;
  ios_server_rpc_fd = inv->rpc;
  int result = 1;
  pthread_cleanup_push(finish, inv);
  const char *const *values = rs_host->environment;
  size_t count = 0;
  while (values[count]) count++;
  env = calloc(count + 1, sizeof(*env));
  if (!env) rs_exit(1);
  for (size_t i = 0; i < count; i++) {
    if (!(env[i] = strdup(values[i]))) rs_exit(1);
  }
  if (rs_chdir(rs_host->cwd)) rs_exit(1);
  result = nvim_main(inv->argc, inv->args);
  pthread_cleanup_pop(1);
  return (void *)(intptr_t)result;
}

static int launch(pthread_t *tid, const RSHost *host, int argc, char **argv, int rpc)
{
  Invocation *inv = calloc(1, sizeof(*inv));
  if (!inv) return -1;
  inv->args = calloc(argc + 2, sizeof(char *));
  if (!inv->args) { free(inv); return -1; }
  inv->rpc = rpc;
  inv->host = host;
  inv->args[inv->argc++] = argv[0];
  if (rpc >= 0) inv->args[inv->argc++] = "--embed";
  for (int i = 1; i < argc; i++) inv->args[inv->argc++] = argv[i];
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 8 * 1024 * 1024);
  int error = pthread_create(tid, &attr, invoke, inv);
  pthread_attr_destroy(&attr);
  if (error) { free(inv->args); free(inv); return -1; }
  return 0;
}

int ios_start_nvim_server_thread(int fd, int argc, char **argv)
{
  if (has_server || launch(&server, rs_host, argc, argv, fd)) {
    close(fd);
    return -1;
  }
  has_server = true;
  return 0;
}

int rs_nvim_run(const RSHost *host, int argc, char **argv)
{
  pthread_t tid;
  void *result;
  if (!host || !host->environment || !host->parser || !host->cwd ||
      host->cwd[0] != '/' || argc < 1 || !argv || launch(&tid, host, argc, argv, -1)) return 1;
  return pthread_join(tid, &result) ? 1 : (int)(intptr_t)result;
}

FILE *rs_fopen(const char *path, const char *mode)
{
  char tmp[PATH_MAX];
  path = rs_path(path, tmp);
  return path ? fopen(path, mode) : NULL;
}

int rs_remove(const char *path)
{
  char tmp[PATH_MAX];
  path = rs_path(path, tmp);
  return path ? remove(path) : -1;
}

int rs_rename(const char *from, const char *to)
{
  char src[PATH_MAX], dest[PATH_MAX];
  from = rs_path(from, src);
  to = rs_path(to, dest);
  return from && to ? rename(from, to) : -1;
}

FILE *rs_stdio(int fd)
{
  if (!rs_host) return NULL;
  return fd == 0 ? rs_host->input : fd == 1 ? rs_host->output : rs_host->error;
}
