#include "rs_internal.h"
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>

extern int nvim_main(int argc, char **argv);
extern void runtime_search_path_validate(void);
extern void update_runtime_search_path_thread(bool force);
_Thread_local const RSHost *rs_host;
_Thread_local int ios_server_rpc_fd = -1;
static _Thread_local char **env;
static _Thread_local char cwd[PATH_MAX];

typedef struct {
  pthread_mutex_t lock;
  RSHost host;
  void *loop;          // NULL before the loop opens and once it is closing
  int refs;
  int pending;         // Workers to wait for. Editor thread only.
  void *paths;
  void (*release_paths)(void *);
} RSSession;

struct RSLaunch {
  RSSession *session;
  RSHost host;
  char **env;
  char cwd[PATH_MAX];
};

static _Thread_local RSSession *session;
static _Thread_local RSLaunch *worker;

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

static void free_env(char **list)
{
  if (list) for (char **v = list; *v; v++) free(*v);
  free(list);
}

static char **copy_env(const char *const *list)
{
  size_t count = 0;
  while (list && list[count]) count++;
  char **copy = calloc(count + 1, sizeof(*copy));
  for (size_t i = 0; copy && i < count; i++) {
    if (!(copy[i] = strdup(list[i]))) {
      free_env(copy);
      return NULL;
    }
  }
  return copy;
}

static void session_release(RSSession *s)
{
  pthread_mutex_lock(&s->lock);
  bool last = --s->refs == 0;
  pthread_mutex_unlock(&s->lock);
  if (!last) return;
  if (s->paths) s->release_paths(s->paths);
  pthread_mutex_destroy(&s->lock);
  free(s);
}

// The host closes its streams when rs_nvim_run returns. Lua keeps the ones it
// was opened with, so anything that can outlive the call gets this instead.
static FILE *null_stream;
static void open_null(void) { null_stream = fopen("/dev/null", "r+"); }

static bool drop_streams(RSHost *host)
{
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  pthread_once(&once, open_null);
  host->input = host->output = host->error = null_stream;
  return null_stream != NULL;
}

static void free_launch(RSLaunch *l)
{
  session_release(l->session);
  free_env(l->env);
  free(l);
}

RSLaunch *rs_launch(void)
{
  // A worker's Lua state goes away when it returns, so it cannot own others.
  if (worker || !session->loop) return NULL;
  runtime_search_path_validate();
  update_runtime_search_path_thread(false);
  RSLaunch *l = calloc(1, sizeof(*l));
  if (!l) return NULL;
  l->host = session->host;
  if (!drop_streams(&l->host) || !(l->env = copy_env((const char *const *)env))) {
    free(l);
    return NULL;
  }
  strlcpy(l->cwd, cwd, sizeof l->cwd);
  l->session = session;
  pthread_mutex_lock(&session->lock);
  session->refs++;
  pthread_mutex_unlock(&session->lock);
  session->pending++;
  return l;
}

void rs_cancel(RSLaunch *l)
{
  if (!l) return;
  rs_done();
  free_launch(l);
}

void rs_done(void) { session->pending--; }
int rs_pending(void) { return session->pending; }

void rs_enter(RSLaunch *l)
{
  worker = l;
  session = l->session;
  rs_host = &l->host;
  env = l->env;
  strlcpy(cwd, l->cwd, sizeof cwd);
}

// Pool threads go on to serve other editors, so leave nothing behind.
void rs_leave(void)
{
  RSLaunch *l = worker;
  l->env = env;
  worker = NULL;
  session = NULL;
  rs_host = NULL;
  env = NULL;
  *cwd = 0;
  free_launch(l);
}

static void set_loop(void *loop)
{
  pthread_mutex_lock(&session->lock);
  session->loop = loop;
  pthread_mutex_unlock(&session->lock);
}

void rs_loop_open(void *loop) { set_loop(loop); }
void rs_loop_closing(void) { set_loop(NULL); }

void *rs_loop_lock(void)
{
  pthread_mutex_lock(&session->lock);
  return session->loop;
}

void rs_loop_unlock(void) { pthread_mutex_unlock(&session->lock); }

void *rs_paths_lock(void)
{
  pthread_mutex_lock(&session->lock);
  return session->paths;
}

void rs_paths_unlock(void) { pthread_mutex_unlock(&session->lock); }

void rs_paths_set(void *paths, void (*release)(void *))
{
  pthread_mutex_lock(&session->lock);
  void *old = session->paths;
  session->paths = paths;
  session->release_paths = release;
  pthread_mutex_unlock(&session->lock);
  if (old) release(old);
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

// Owned by the thread that waits for the editor.
typedef struct {
  pthread_t thread;
  pthread_mutex_t lock;
  pthread_cond_t changed;
  bool done, running;
  int status;
} Run;

typedef struct {
  const RSHost *host;
  int argc;
  char **args;
  int rpc;
  Run *run;
} Invocation;

static _Thread_local Run *server;
static _Thread_local Run *run;
static _Thread_local int exit_status;

static void post(int status, bool running)
{
  if (!run) return;
  Run *r = run;
  run = NULL;
  pthread_mutex_lock(&r->lock);
  r->status = status;
  r->running = running;
  r->done = true;
  pthread_cond_signal(&r->changed);
  pthread_mutex_unlock(&r->lock);
}

static int wait_for(Run *r)
{
  pthread_mutex_lock(&r->lock);
  while (!r->done) pthread_cond_wait(&r->changed, &r->lock);
  pthread_mutex_unlock(&r->lock);
  if (r->running) pthread_detach(r->thread);
  else pthread_join(r->thread, NULL);
  int status = r->status;
  pthread_cond_destroy(&r->changed);
  pthread_mutex_destroy(&r->lock);
  free(r);
  return status;
}

static _Thread_local bool returned;
bool rs_returned(void) { return returned; }

void rs_return(int status)
{
  returned = true;
  if (server) wait_for(server);  // It borrows this host.
  server = NULL;
  drop_streams(&session->host);
  post(status, true);
}

_Noreturn void rs_exit(int status)
{
  exit_status = status;
  pthread_exit(NULL);
}

static void finish(void *arg)
{
  Invocation *inv = arg;
  rs_unwatch();
  if (ios_server_rpc_fd >= 0) close(ios_server_rpc_fd);
  if (server) wait_for(server);
  free_env(env);
  if (session) {
    rs_loop_closing();
    session_release(session);
  }
  free(inv->args);
  free(inv);
  post(exit_status, false);
}

static void *invoke(void *arg)
{
  Invocation *inv = arg;
  rs_host = inv->host;
  ios_server_rpc_fd = inv->rpc;
  run = inv->run;
  pthread_cleanup_push(finish, inv);
  session = calloc(1, sizeof(*session));
  if (!session) rs_exit(1);
  pthread_mutex_init(&session->lock, NULL);
  session->refs = 1;
  session->host = *inv->host;
  rs_host = &session->host;
  env = copy_env(rs_host->environment);
  if (!env) rs_exit(1);
  if (rs_chdir(rs_host->cwd)) rs_exit(1);
  exit_status = nvim_main(inv->argc, inv->args);
  pthread_cleanup_pop(1);
  return NULL;
}

static Run *launch(const RSHost *host, int argc, char **argv, int rpc)
{
  Invocation *inv = calloc(1, sizeof(*inv));
  Run *r = calloc(1, sizeof(*r));
  char **args = calloc(argc + 2, sizeof(char *));
  if (!inv || !r || !args) goto fail;
  *inv = (Invocation){ .host = host, .args = args, .rpc = rpc, .run = r };
  args[inv->argc++] = argv[0];
  if (rpc >= 0) args[inv->argc++] = "--embed";
  for (int i = 1; i < argc; i++) args[inv->argc++] = argv[i];
  pthread_mutex_init(&r->lock, NULL);
  pthread_cond_init(&r->changed, NULL);
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 8 * 1024 * 1024);
  int error = pthread_create(&r->thread, &attr, invoke, inv);
  pthread_attr_destroy(&attr);
  if (!error) return r;
fail:
  free(args);
  free(r);
  free(inv);
  return NULL;
}

int ios_start_nvim_server_thread(int fd, int argc, char **argv)
{
  if (server || !(server = launch(rs_host, argc, argv, fd))) {
    close(fd);
    return -1;
  }
  return 0;
}

int rs_nvim_run(const RSHost *host, int argc, char **argv)
{
  if (!host || !host->environment || !host->parser || !host->cwd ||
      host->cwd[0] != '/' || argc < 1 || !argv) return 1;
  Run *r = launch(host, argc, argv, -1);
  return r ? wait_for(r) : 1;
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
