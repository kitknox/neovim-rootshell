// Included inside libuv's unix/process.c, with access to uv handle helpers.
// No kernel process IDs. All lifecycle callbacks run on the originating loop.
#include "rs_internal.h"
#include <pthread.h>
#include <sys/socket.h>

typedef struct RSJob {
  struct RSJob *next;
  uv_async_t done;
  pthread_t owner;
  uv_process_t *process;
  int id, status, signal;
  void (*cancel)(int);
} RSJob;

static pthread_mutex_t jobs_lock = PTHREAD_MUTEX_INITIALIZER;
static RSJob *jobs;
static int next_id = 1;

static void job_done(int id, int code)
{
  pthread_mutex_lock(&jobs_lock);
  for (RSJob *j = jobs; j; j = j->next) {
    if (j->id == id) {
      j->status = code;
      uv_async_send(&j->done);
      break;
    }
  }
  pthread_mutex_unlock(&jobs_lock);
}

static void job_free(uv_handle_t *h) { free(h->data); }

static void job_detach(uv_process_t *p, bool cancel)
{
  pthread_mutex_lock(&jobs_lock);
  RSJob **slot = &jobs;
  while (*slot && (*slot)->process != p) slot = &(*slot)->next;
  RSJob *j = *slot;
  if (j) *slot = j->next;
  pthread_mutex_unlock(&jobs_lock);
  if (j) {
    if (cancel) j->cancel(j->id);
    uv_close((uv_handle_t *)&j->done, job_free);
  }
}

static void job_exit(uv_async_t *done)
{
  RSJob *j = done->data;
  uv_process_t *p = j->process;
  int code = j->status, sig = j->signal;
  job_detach(p, false);
  uv__handle_stop(p);
  if (p->exit_cb) p->exit_cb(p, code, sig);
}

static int job_kill(int pid, int sig)
{
  if (!rs_host || pid == INT_MIN) return UV_ESRCH;
  int id = abs(pid);
  void (*cancel)(int) = NULL;
  pthread_mutex_lock(&jobs_lock);
  for (RSJob *j = jobs; j; j = j->next) {
    if (j->id == id && pthread_equal(j->owner, pthread_self())) {
      j->signal = sig;
      cancel = j->cancel;
      break;
    }
  }
  pthread_mutex_unlock(&jobs_lock);
  if (!cancel) return UV_ESRCH;
  if (sig) cancel(id);
  return 0;
}

static int job_spawn(uv_loop_t *loop, uv_process_t *p, const uv_process_options_t *opts)
{
  uv__handle_init(loop, (uv_handle_t *)p, UV_PROCESS);
  uv__queue_init(&p->queue);
  p->status = 0;
  p->pid = 0;
  if (!rs_host || !rs_host->launch || !rs_host->cancel || !opts->args || !opts->args[0]
      || opts->stdio_count > 3 || (opts->flags & (UV_PROCESS_SETUID | UV_PROCESS_SETGID))) {
    return UV_ENOSYS;
  }
  if (!rs_host->executable || !rs_host->executable(opts->file)) return UV_ENOENT;
  char path[PATH_MAX];
  const char *cwd = opts->cwd ? rs_path(opts->cwd, path) : rs_getcwd(path, sizeof path);
  if (!cwd) return UV__ERR(errno);
  int fd[3] = { -1, -1, -1 };
  int err = UV_EINVAL;
  for (int i = 0; i < opts->stdio_count; ++i) {
    uv_stdio_container_t *io = &opts->stdio[i];
    if (io->flags == UV_IGNORE) continue;
    if (io->flags == UV_INHERIT_FD) {
      // Never borrow the app's standard descriptors.
      if (io->data.fd <= 2) continue;
      fd[i] = dup(io->data.fd);
      if (fd[i] < 0) { err = UV__ERR(errno); goto fail; }
    } else if ((io->flags & UV_CREATE_PIPE) && io->data.stream->type == UV_NAMED_PIPE) {
      int pair[2];
      if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair)) { err = UV__ERR(errno); goto fail; }
      fd[i] = pair[1];
      int r = uv_pipe_open((uv_pipe_t *)io->data.stream, pair[0]);
      if (r) { close(pair[0]); err = r; goto fail; }
    } else goto fail;
  }
  RSJob *j = calloc(1, sizeof *j);
  if (!j) { err = UV_ENOMEM; goto fail; }
  err = uv_async_init(loop, &j->done, job_exit);
  if (err) { free(j); goto fail; }
  j->done.data = j;
  j->process = p;
  j->cancel = rs_host->cancel;
  j->owner = pthread_self();
  p->exit_cb = opts->exit_cb;
  pthread_mutex_lock(&jobs_lock);
  if (next_id == INT_MAX) next_id = 1;
  j->id = p->pid = next_id++;
  j->next = jobs;
  jobs = j;
  pthread_mutex_unlock(&jobs_lock);
  uv__handle_start(p);
  rs_host->launch(j->id, opts->args, cwd, opts->env ? opts->env : rs_environ(),
                  fd[0], fd[1], fd[2], job_done);
  return 0;
fail:
  for (int i = 0; i < 3; i++) if (fd[i] >= 0) close(fd[i]);
  return err;
}
