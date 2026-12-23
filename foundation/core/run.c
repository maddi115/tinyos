// run.c - maddis's side of the mailbox: start an app, do what its notes ask, notice how it ends.
//
// A guest can write anything into the mailbox, at any moment, even while we read it. So every
// note is copied out first and checked after, and we keep our own count of what is done.
#define _GNU_SOURCE
#include "core.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define GUEST_DISK  (1l << 20)           // a guest's files: 1 MB in all
#define GUEST_FILES 100
#define LOAD(x)     __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define STORE(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)

static void wake(unsigned *at) { syscall(SYS_futex, at, FUTEX_WAKE, 1, NULL, NULL, 0); }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

static volatile sig_atomic_t stop_now;
static void on_stop(int s) { (void)s; stop_now = 1; }

// ================= THE APP'S OWN FILES =================
// `dir` is an open folder. Names can't hold a slash, and links are never followed,
// so there is no way out of it.
static int files_open(const App *a) {
    char p[PATH_MAX];
    PATHF(p, "%s/files", a->dir);
    mkdir(p, 0755);
    return open(p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

static int file_open(int dir, const char *name) {
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1)) { close(fd); fd = -1; }
    return fd;
}

static int file_read(int dir, const char *name, char *out, unsigned *len) {
    int fd = file_open(dir, name);
    if (fd < 0) return MADDIS_NOT_FOUND;
    ssize_t n = 0, r;
    while (n < MADDIS_FILE_MAX && (r = read(fd, out + n, (size_t)(MADDIS_FILE_MAX - n))) > 0) n += r;
    close(fd);
    *len = (unsigned)n;
    return 0;
}

// the new file is written beside the old one and then takes its place in one step,
// so a power cut leaves the old file or the new one, never half of each
static int file_write(int dir, const char *name, const char *data, unsigned len) {
    const char *tmp = ".saving";
    unlinkat(dir, tmp, 0);
    int fd = openat(dir, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) return MADDIS_FULL;
    int ok = write(fd, data, len) == (ssize_t)len && fsync(fd) == 0;
    close(fd);
    if (ok && renameat(dir, tmp, dir, name) == 0) return 0;
    unlinkat(dir, tmp, 0);
    return MADDIS_FULL;
}

// every file the app can see: list them, and add up their size (leaving out `skip`)
static long files_all(int dir, const char *skip, char *list, unsigned *len, int *count) {
    long total = 0;
    int copy = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *d = copy < 0 ? NULL : fdopendir(copy);
    if (!d) return 0;
    for (struct dirent *e; (e = readdir(d)); ) {
        struct stat st;
        if (!name_is_ok(e->d_name) || fstatat(dir, e->d_name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode)) continue;
        if (skip && !strcmp(skip, e->d_name)) continue;
        total += st.st_size;
        if (count) ++*count;
        size_t n = strlen(e->d_name);
        if (list && *len + n + 1 < MADDIS_FILE_MAX) { memcpy(list + *len, e->d_name, n); list[*len + n] = '\n'; *len += (unsigned)n + 1; }
    }
    closedir(d);
    return total;
}

// ================= ONE NOTE =================
typedef struct { unsigned op, len; char name[64]; char data[MADDIS_FILE_MAX + 1]; } Note;

static int do_note(const App *a, int dir, const Note *n, char *out, unsigned *len) {
    static double last_notify = -10;
    int has_name = n->op == OP_WRITE || n->op == OP_READ || n->op == OP_DELETE;
    if (has_name && (dir < 0 || !name_is_ok(n->name))) return MADDIS_NOT_ALLOWED;
    switch (n->op) {
    case OP_READ:   return file_read(dir, n->name, out, len);
    case OP_DELETE: { int fd = file_open(dir, n->name); if (fd < 0) return MADDIS_NOT_FOUND; close(fd);
                      return unlinkat(dir, n->name, 0) ? MADDIS_NOT_FOUND : 0; }
    case OP_LIST:   if (dir >= 0) files_all(dir, NULL, out, len, NULL);
                    return 0;
    case OP_WRITE:
        if (a->guest) {
            int count = 0;
            long used = files_all(dir, n->name, NULL, NULL, &count);
            if (used + n->len > GUEST_DISK || count >= GUEST_FILES) return MADDIS_FULL;
        }
        return file_write(dir, n->name, n->data, n->len);
    case OP_NOTIFY: {
        if (!a->may_notify) return MADDIS_NOT_ALLOWED;
        if (now() - last_notify < 1.0) return MADDIS_FULL;                 // one a second is plenty
        last_notify = now();
        char say[512];
        snprintf(say, sizeof say, "%s: %.*s", a->name, 400, n->data);      // always with its name in front
        return island_say(say) ? 0 : MADDIS_NOT_FOUND;
    }
    case OP_LIVE:
        if (!a->may_live) return MADDIS_NOT_ALLOWED;
        if (!live_value(n->name, out, 256)) return MADDIS_NOT_FOUND;
        *len = (unsigned)strlen(out);
        return 0;
    }
    return MADDIS_NOT_ALLOWED;
}

// ================= WATCHING =================
static double cpu_seconds(pid_t p) {
    char path[64], s[512];
    snprintf(path, sizeof path, "/proc/%d/stat", p);
    FILE *f = fopen(path, "re");
    if (!f) return 0;
    size_t n = fread(s, 1, sizeof s - 1, f);
    fclose(f);
    s[n] = 0;
    unsigned long u = 0, k = 0;
    char *end = strrchr(s, ')');
    if (end) sscanf(end + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &u, &k);
    return (double)(u + k) / (double)sysconf(_SC_CLK_TCK);
}

Result run_app(const App *a, int quiet) {
    int fd = memfd_create("maddis-mailbox", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0 || ftruncate(fd, sizeof(Mailbox)) || fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL)) return RAN_ERROR;
    Mailbox *box = mmap(NULL, sizeof *box, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (box == MAP_FAILED) return RAN_ERROR;
    static Note note;
    static char out[MADDIS_FILE_MAX];
    int dir = files_open(a);

    stop_now = 0;
    struct sigaction on = { .sa_handler = on_stop };
    sigaction(SIGINT, &on, NULL);
    sigaction(SIGTERM, &on, NULL);

    pid_t p = box_start(a, fd);
    close(fd);
    if (p < 0) { munmap(box, sizeof *box); if (dir >= 0) close(dir); return RAN_ERROR; }

    unsigned done = 0, answers = 0;                      // our own counts: the ones in the box can be scribbled on
    Result why = RAN_OK;
    int st = 0, gone = 0;
    double look_at = now() + 1, used[11] = { 0 };        // the guest's CPU time, second by second
    int second = 0;
    for (;;) {
        unsigned head = LOAD(box->head);
        if (head - done > BOX_SLOTS) { why = RAN_BAD_NOTES; break; }
        if (head != done) {
            Slot *s = &box->slot[done % BOX_SLOTS];
            note.op = LOAD(s->op);
            note.len = LOAD(s->len);
            if (note.len > MADDIS_FILE_MAX) { why = RAN_BAD_NOTES; break; }
            memcpy(note.name, s->name, sizeof note.name);
            note.name[sizeof note.name - 1] = 0;
            memcpy(note.data, s->data, note.len);
            note.data[note.len] = 0;
            STORE(box->tail, ++done);
            wake(&box->tail);
            if (note.op == OP_PRINT) { if (!quiet) print_clean(a->name, note.data, note.len); }
            else {
                unsigned len = 0;
                int r = do_note(a, dir, &note, out, &len);
                if (len) memcpy(box->reply.data, out, len);
                box->reply.len = len;
                box->reply.result = r;
                STORE(box->replies, ++answers);
                wake(&box->replies);
            }
            if (!stop_now) continue;
        }
        if (stop_now) { why = RAN_STOPPED; break; }
        if (gone) break;                                                   // it ended, and its last notes are done
        if (waitpid(p, &st, WNOHANG) == p) { gone = 1; continue; }         // go round once more for those notes
        if (a->guest && now() >= look_at) {
            look_at = now() + 1;
            double u = cpu_seconds(p), before = second >= 10 ? used[(second - 10) % 11] : 0;
            used[second++ % 11] = u;
            if (second > 10 && u - before > 8) { why = RAN_TOO_MUCH_CPU; break; }
        }
        STORE(box->core_asleep, 1);
        struct timespec t = { 0, 50 * 1000000 };
        if (LOAD(box->head) == done) syscall(SYS_futex, &box->head, FUTEX_WAIT, done, &t, NULL, 0);
        STORE(box->core_asleep, 0);
    }
    if (!gone) { kill(p, SIGKILL); while (waitpid(p, &st, 0) < 0 && errno == EINTR) {} }
    int started = LOAD(box->started) != 0;
    munmap(box, sizeof *box);
    if (dir >= 0) close(dir);
    if (why != RAN_OK) return why;
    if (WIFSIGNALED(st)) {
        int s = WTERMSIG(st);
        if (a->guest && s == SIGSYS) return RAN_ESCAPING;
        if (a->guest && (s == SIGKILL || !started)) return RAN_TOO_MUCH_RAM;    // it did not fit in its memory
        return RAN_CRASHED;
    }
    if (a->guest && WEXITSTATUS(st) == 97) return RAN_ERROR;
    return RAN_OK;
}
