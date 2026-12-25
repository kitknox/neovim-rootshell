#include "rootshell.h"
#include "SharedGrammars.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static bool allowed(const char *path) {
    assert(path[0] == '/');
    if (strstr(path, "/rs-missing-parent/")) {
        errno = ENOENT;
        return false;
    }
    if (strstr(path, "/rs-denied")) {
        errno = EACCES;
        return false;
    }
    return true;
}

static void *reply(void *arg) {
    int fd = (int)(intptr_t)arg;
    char request[4096] = {0};
    size_t pos = 0;
    while (!strstr(request, "\"check\"")) {
        ssize_t len = read(fd, request + pos, sizeof(request) - pos - 1);
        assert(len > 0);
        pos += len;
    }
    const char *body = "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"ok\"}";
    dprintf(fd, "Content-Length: %zu\r\n\r\n%s", strlen(body), body);
    while (read(fd, request, sizeof request) > 0) {}
    close(fd);
    return NULL;
}

static bool start(const char *name, const char *workspace, int fd) {
    pthread_t thread;
    assert(!strcmp(name, "lua") && workspace[0] == '/');
    assert(!pthread_create(&thread, NULL, reply, (void *)(intptr_t)fd));
    pthread_detach(thread);
    return true;
}

static bool executable(const char *name) { return !strcmp(name, "example"); }

static void cancel(int id) { (void)id; }

static void launch(int id, char **args, const char *cwd, char **env, int input, int output,
                   int error, void (*done)(int,int)) {
    assert(!strcmp(args[0], "example") && !strcmp(args[1], "two words"));
    assert(!strcmp(strrchr(cwd, '/'), "/work"));
    if (output >= 0) { dprintf(output, "out"); close(output); }
    if (error >= 0) { dprintf(error, "err"); close(error); }
    if (input >= 0) close(input);
    done(id, 7);
}

static int shell(char **argv, const char *cwd, char **env, const char *input, size_t len,
                 char **out, size_t *count) {
    assert(!strcmp(argv[0], "example") && !strcmp(argv[1], "two words") && !argv[2]);
    assert(len == 4 && !memcmp(input, "pipe", 4));
    assert(!strcmp(strrchr(cwd, '/'), "/work"));
    *out = strdup("result");
    *count = 6;
    return 0;
}

static void cli(RSHost host, const char *name, char **args, int status) {
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/%s.out", host.cwd, name);
    host.output = fopen(path, "w");
    snprintf(path, sizeof path, "%s/%s.err", host.cwd, name);
    host.error = fopen(path, "w");
    assert(host.output && host.error);
    int n = 0;
    while (args[n]) n++;
    int result = rs_nvim_run(&host, n, args);
    fclose(host.output);
    fclose(host.error);
    fprintf(stderr, "%s exited %d\n", name, result);
    assert(status ? result != 0 : result == 0);
}

// A host stream that notices use after rs_nvim_run has returned.
static atomic_int returned, stale;
static int watch(void *cookie, const char *data, int len) {
    (void)data;
    if ((intptr_t)cookie <= returned) stale = 1;
    return len;
}

// Quit with something still running. The caller must not wait for it.
static void busy(RSHost host, const char *name, int expected) {
    char script[64];
    snprintf(script, sizeof script, "+luafile $HOME/%s.lua", name);
    time_t start = time(NULL);
    host.output = host.error = funopen((void *)(intptr_t)(returned + 1), NULL, watch, NULL, NULL);
    setvbuf(host.output, NULL, _IONBF, 0);
    char *args[] = {"nvim", "--headless", "-u", "NONE", "-i", "NONE", script, "+qa!"};
    int status = rs_nvim_run(&host, 8, args);
    returned++;
    fprintf(stderr, "%s exited %d\n", name, status);
    assert(status == expected);
    assert(time(NULL) - start < 4);
}

// End a pending uv.fs_open. Nobody receives the file, so it must get closed.
static void open_pipe(const char *dir, const char *name) {
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    int fd = open(path, O_WRONLY);
    while (write(fd, "x", 1) == 1) usleep(20000);  // Until alarm()
    assert(errno == EPIPE);
    close(fd);
}

static int open_files(void) {
    int n = 0;
    for (int fd = 0; fd < 1024; fd++) n += fcntl(fd, F_GETFD) != -1;
    return n;
}

static void *headless(void *arg) {
    char *args[] = {"nvim", "--headless", "-u", "NONE", "-i", "NONE", "+luafile $HOME/check.lua",
                    "+luafile $HOME/workers.lua", "+qa!"};
    return (void *)(intptr_t)rs_nvim_run(arg, 9, args);
}

static void *interactive(void *arg) {
    char *args[] = {"nvim", "-u", "NONE", "-i", "NONE"};
    return (void *)(intptr_t)rs_nvim_run(arg, 5, args);
}

int main(int argc, char **argv) {
    assert(argc == 3 || argc == 4);
    alarm(45);
    signal(SIGPIPE, SIG_IGN);
    char initial[PATH_MAX];
    assert(getcwd(initial, sizeof initial));
    RSHost hosts[2] = {0};
    const char *env[2][6] = {0};
    for (int i = 0; i < 2; i++) {
        char *home, *runtime, *dir;
        asprintf(&dir, "%s/%d", argv[1], i);
        asprintf(&home, "HOME=%s", dir);
        asprintf(&runtime, "VIMRUNTIME=%s", argv[2]);
        env[i][0] = home;
        env[i][1] = runtime;
        env[i][2] = "TERM=xterm-ghostty";
        env[i][3] = "LANG=en_US.UTF-8";
        env[i][4] = "SHELL=sh";
        hosts[i] = (RSHost){.id=i+1, .allowed=allowed, .environment=env[i], .cwd=dir, .parser=rootshell_grammar,
            .input=stdin, .output=stdout, .error=stderr, .columns=93, .rows=31, .launch=launch, .cancel=cancel, .executable=executable, .shell=shell, .start_lsp=start};
    }
    cli(hosts[0], "help", (char *[]){"nvim", "--help", NULL}, 0);
    cli(hosts[1], "version", (char *[]){"nvim", "-v", NULL}, 0);
    cli(hosts[0], "version", (char *[]){"nvim", "--version", NULL}, 0);
    cli(hosts[0], "invalid", (char *[]){"nvim", "--bad-option", NULL}, 1);
    cli(hosts[0], "api", (char *[]){"nvim", "--api-info", NULL}, 0);
    cli(hosts[0], "commands", (char *[]){"nvim", "--headless", "--clean", "--startuptime", "startup.log",
        "--cmd", "let g:test = 42", "-c", "echo g:test", "+lua io.stdout:write('out-ok')", "+qa!", NULL}, 0);
    cli(hosts[0], "script", (char *[]){"nvim", "-l", "script.lua", "two words", "-n", NULL}, 0);
    cli(hosts[0], "edit", (char *[]){"nvim", "--headless", "-u", "NONE", "-i", "NONE",
        "-n", "-R", "-O", "+2", "-c", "lua assert(vim.o.readonly and vim.fn.line('.') == 2 and vim.fn.winnr('$') == 2)",
        "-c", "lua io.stdout:write(vim.fn.argv(0), vim.fn.argv(1))", "+qa!", "--", "a file.txt", "-name", NULL}, 0);
    char path[PATH_MAX];
    int files = open_files();
    const char *pipes[] = {"pipe", "pipe-open", "pipe-thread", "pipe-pool"};
    for (int i = 0; i < 4; i++) {
        snprintf(path, sizeof path, "%s/%s", hosts[1].cwd, pipes[i]);
        assert(!mkfifo(path, 0600));
    }
    busy(hosts[1], "boundary", 1);
    while (open_files() > files) usleep(20000);  // The loop gets closed. Until alarm()
    busy(hosts[1], "linger", 1);
    snprintf(path, sizeof path, "%s/linger", hosts[1].cwd);
    assert(access(path, F_OK));  // Still running
    busy(hosts[1], "closing", 1);
    open_pipe(hosts[1].cwd, "pipe-thread");
    busy(hosts[1], "pool", 0);
    open_pipe(hosts[1].cwd, "pipe-pool");
    busy(hosts[1], "request", 1);
    open_pipe(hosts[1].cwd, "pipe-open");
    snprintf(path, sizeof path, "%s/pipe", hosts[1].cwd);
    int pipe_fd = open(path, O_WRONLY | O_NONBLOCK);
    assert(pipe_fd >= 0 && write(pipe_fd, "x", 1) == 1);
    close(pipe_fd);
    while (open_files() > files + 1) usleep(20000);  // request.lua leaves one open
    for (int i = 0; i < 3; i++) {
        pthread_t threads[2];
        for (int j = 0; j < 2; j++) assert(!pthread_create(&threads[j], NULL, headless, &hosts[j]));
        for (int j = 0; j < 2; j++) {
            void *result;
            assert(!pthread_join(threads[j], &result) && !result);
        }
    }
    if (argc == 4) {
        char *args[] = {"nvim", "--headless", "-i", "NONE", "+qa!"};
        for (int i = 0; i < 2; i++) assert(!rs_nvim_run(hosts, 5, args));
    }
    char final[PATH_MAX];
    assert(!getenv("RS_EDITOR") && getcwd(final, sizeof final) && !strcmp(initial, final));
    fprintf(stderr,"Concurrent editor tests passed\n");
    int in[2], out[2];
    assert(!pipe(in) && !pipe(out));
    hosts[0].input = fdopen(in[0], "r");
    hosts[0].output = fdopen(out[1], "w");
    pthread_t thread;
    assert(!pthread_create(&thread, NULL, interactive, &hosts[0]));
    struct pollfd pfd = {.fd=out[0], .events=POLLIN};
    char buf[8192];
    for (int i = 0; i < 70; i++) {
        while (poll(&pfd, 1, 0) > 0) {
            ssize_t n = read(out[0], buf, sizeof buf);
            assert(n > 0);
            write(1, buf, n);
        }
        if (i == 10) rs_nvim_resize(1, 123, 37);
        if (i == 14) rs_nvim_resize(2, 66, 18);
        if (i == 18) dprintf(in[1], ":call writefile([string(&columns),string(&lines)], 'fallback')\r");
        if (i == 24) dprintf(in[1], "\033[?2048;2$y\033[?2031;2$y\033[48;42;131;840;1310t\033[?997;2n");
        if (i == 29) dprintf(in[1], "\033]11;rgb:ffff/ffff/ffff\007\033[0n");
        if (i == 35) dprintf(in[1], ":call writefile([string(&columns),string(&lines),&term,&background], 'dims')\r");
        if (i == 37) rs_nvim_theme_changed(1);
        if (i == 40) dprintf(in[1], "\033]11;rgb:0000/0000/0000\007\033[0n");
        if (i == 43) dprintf(in[1], ":call writefile([&background], 'dark')\r");
        if (i == 45) dprintf(in[1], ":set background=light\r");
        if (i == 48) rs_nvim_theme_changed(1);
        if (i == 51) dprintf(in[1], "\033]11;rgb:0000/0000/0000\007\033[0n");
        if (i == 55) dprintf(in[1], ":call writefile([&background], 'pinned')\r");
        if (i == 58) dprintf(in[1], ":qa!\r");
        usleep(50000);
    }
    void *status;
    assert(!pthread_join(thread, &status) && !status);
    assert(!stale);
    return 0;
}
