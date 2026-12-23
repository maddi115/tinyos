// box.c - the sandbox. Two locks, one for each moment a stranger's code could hurt you.
//
// 1. BUILDING. Compiling reads files, and source code can say "put that file in the program".
//    So gcc runs in a tiny pretend computer: it sees the compiler, the app's folder and maddis.h.
//    Your files are not there, and neither is the internet.
//
// 2. RUNNING. Linux itself is told to refuse everything the program asks for, except: open its
//    mailbox, wait, and exit. That is in place before its first line runs, and cannot be undone.
//    It has no way to name a file or a website, so there is nothing to forbid one by one.
//
// If a lock cannot be put on, the guest does not run.
#define _GNU_SOURCE
#include "core.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/futex.h>
#include <linux/seccomp.h>
#include <sched.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef __x86_64__
#error "the sandbox is only written (and tested) for x86_64 so far"
#endif

#define GUEST_RAM (64ul << 20)

static void limit(int what, rlim_t max) { struct rlimit r = { max, max }; setrlimit(what, &r); }

// ================= LOCK 1: THE BUILD BOX =================
static int put(const char *path, const char *text) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    int ok = write(fd, text, strlen(text)) == (ssize_t)strlen(text);
    close(fd);
    return ok;
}

// make `from` appear in the box as `to`
static int show(const char *from, const char *to, int writable) {
    struct stat st;
    if (stat(from, &st)) return 0;
    if (S_ISDIR(st.st_mode)) mkdir(to, 0755); else close(open(to, O_CREAT | O_WRONLY | O_CLOEXEC, 0644));
    if (mount(from, to, NULL, MS_BIND | MS_REC, NULL)) return 0;   // (REC: WSL has mounts of its own inside /usr)
    if (writable) return 1;
    struct statvfs v;
    if (statvfs(to, &v)) return 0;
    unsigned long keep = 0;                                       // flags the real one has must stay
    if (v.f_flag & ST_NODEV) keep |= MS_NODEV;
    if (v.f_flag & ST_NOEXEC) keep |= MS_NOEXEC;
    if (v.f_flag & ST_NOATIME) keep |= MS_NOATIME;
    if (v.f_flag & ST_RELATIME) keep |= MS_RELATIME;
    return mount(NULL, to, NULL, MS_BIND | MS_REMOUNT | MS_RDONLY | MS_NOSUID | keep, NULL) == 0;
}

static int enter_build_box(const App *a) {
    char box[PATH_MAX], core[PATH_MAX], map[64];
    PATHF(box, "%s/build/box", home);
    PATHF(core, "%s/core", home);
    unsigned uid = getuid(), gid = getgid();
    if (unshare(CLONE_NEWUSER | CLONE_NEWNS | CLONE_NEWNET | CLONE_NEWIPC)) return 0;
    put("/proc/self/setgroups", "deny");
    snprintf(map, sizeof map, "%u %u 1", uid, uid);
    if (!put("/proc/self/uid_map", map)) return 0;
    snprintf(map, sizeof map, "%u %u 1", gid, gid);
    if (!put("/proc/self/gid_map", map)) return 0;
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL)) return 0;
    if (mount("box", box, "tmpfs", MS_NOSUID | MS_NODEV, "size=64m") || chdir(box)) return 0;
    mkdir("tmp", 0777);
    mkdir("dev", 0755);
    mkdir("etc", 0755);
    if (access("/etc/alternatives", F_OK) == 0 && !show("/etc/alternatives", "etc/alternatives", 0)) return 0;   // Ubuntu's gcc is a link through here
    if (!show("/usr", "usr", 0) || !show("/dev/null", "dev/null", 1)) return 0;
    const char *const top[] = { "bin", "lib", "lib64", NULL };
    for (int i = 0; top[i]; i++) {
        char real[32], to[64];
        ssize_t n;
        snprintf(real, sizeof real, "/%s", top[i]);
        if ((n = readlink(real, to, sizeof to - 1)) > 0) { to[n] = 0; if (symlink(to, top[i])) return 0; }
        else if (access(real, F_OK) == 0 && !show(real, top[i], 0)) return 0;
    }
    if (!show(a->dir, "src", 0) || !show(core, "core", 0) || !show(a->out, "out", 1)) return 0;
    if (syscall(SYS_pivot_root, ".", ".") || umount2(".", MNT_DETACH) || chdir("/")) return 0;
    limit(RLIMIT_CPU, 20);
    limit(RLIMIT_AS, 1ul << 30);
    limit(RLIMIT_FSIZE, 32ul << 20);
    limit(RLIMIT_CORE, 0);
    return prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0;
}

int box_build(const App *a) {
    static char src[64][PATH_MAX];
    const char *arg[96];
    int n = 0, files = 0;
    char prog[PATH_MAX], inc[PATH_MAX], start[PATH_MAX], box[PATH_MAX];

    DIR *d = opendir(a->dir);
    if (!d) return 0;
    for (struct dirent *e; (e = readdir(d)) && files < 64; ) {
        size_t len = strlen(e->d_name);
        if (len < 3 || strcmp(e->d_name + len - 2, ".c") || !name_is_ok(e->d_name)) continue;
        PATHF(src[files++], "%s/%s", a->guest ? "/src" : a->dir, e->d_name);
    }
    closedir(d);
    if (!files) { printf("  there is no .c file in %s\n", a->dir); return 0; }

    PATHF(prog, "%s/app", a->guest ? "/out" : a->out);
    if (a->guest) { strcpy(inc, "-I/core"); strcpy(start, "/core/app.c"); }
    else { PATHF(inc, "-I%s/core", home); PATHF(start, "%s/core/app.c", home); }
    arg[n++] = "gcc"; arg[n++] = "-std=gnu17"; arg[n++] = "-O2"; arg[n++] = "-Wall"; arg[n++] = inc;
    if (a->guest) {
        const char *const f[] = { "-DMADDIS_GUEST", "-ffreestanding", "-nostdlib", "-static", "-fno-pie", "-no-pie",
                                  "-fno-stack-protector", "-fcf-protection=none", NULL };
        for (int i = 0; f[i]; i++) arg[n++] = f[i];
    } else arg[n++] = "-g";
    for (int i = 0; i < files; i++) arg[n++] = src[i];
    arg[n++] = start; arg[n++] = "-o"; arg[n++] = prog;
    arg[n++] = a->guest ? "-lgcc" : "-lm";
    arg[n] = NULL;

    char old[PATH_MAX];
    PATHF(old, "%s/app", a->out);
    unlink(old);                                                  // never run a leftover if this build fails
    PATHF(box, "%s/build/box", home);
    mkdir(box, 0755);

    int say[2];
    if (pipe2(say, O_CLOEXEC)) return 0;
    fflush(stdout);
    pid_t p = fork();
    if (p < 0) return 0;
    if (p == 0) {
        setsid();
        int nul = open("/dev/null", O_RDWR);
        dup2(nul, 0); dup2(say[1], 1); dup2(say[1], 2);
        if (a->guest) {
            close_range(3, ~0u, 0);
            if (!enter_build_box(a)) _exit(99);
            char *const env[] = { "PATH=/usr/bin", "LC_ALL=C", "TMPDIR=/tmp", NULL };
            alarm(60);
            execve("/usr/bin/gcc", (char *const *)arg, env);
        } else execvp("gcc", (char *const *)arg);
        _exit(98);
    }
    close(say[1]);
    static char text[32768];
    size_t got = 0;
    for (ssize_t r; got < sizeof text && (r = read(say[0], text + got, sizeof text - got)) > 0; ) got += (size_t)r;
    close(say[0]);
    int st = 0;
    while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
    if (got) print_clean("gcc", text, got);
    if (WIFEXITED(st) && WEXITSTATUS(st) == 0) return 1;
    if (WIFEXITED(st) && WEXITSTATUS(st) == 99)
        printf("  this Linux would not let me build the sandbox, so guest apps can't run here.\n");
    else if (WIFEXITED(st) && WEXITSTATUS(st) == 98) printf("  gcc is missing. install it with:  sudo apt install -y gcc\n");
    else {
        printf("  %s did not build.\n", a->name);
        if (a->guest && memmem(text, got, "undefined reference", 19))
            printf("  guest apps can only use what is in maddis.h (maddis_print, not printf).\n");
    }
    return 0;
}

// ================= LOCK 2: RUNNING =================
#define NR   offsetof(struct seccomp_data, nr)
#define ARG(i) (offsetof(struct seccomp_data, args) + (i) * 8)               // the low half of argument i
#define GET(at)          BPF_STMT(BPF_LD | BPF_W | BPF_ABS, (at))
#define IS(v, yes, no)   BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (v), (yes), (no))
#define YES              BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)
#define KILL             BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS)

static int lock_forever(void) {
    // Read it top to bottom. Anything that is not on the list ends the program on the spot.
    struct sock_filter rule[] = {
        GET(offsetof(struct seccomp_data, arch)), IS(AUDIT_ARCH_X86_64, 1, 0), KILL,
        GET(NR),
        IS(SYS_exit_group, 0, 1), YES,
        IS(SYS_futex, 0, 4), GET(ARG(1)), IS(FUTEX_WAIT, 1, 0), IS(FUTEX_WAKE, 0, 1), YES,   // wait and wake (falls through to KILL)
        GET(NR),
        IS(SYS_mmap, 0, 7),                                              // memory: only the mailbox itself, never as code
            GET(ARG(4)), IS(BOX_FD, 0, 4),
            GET(ARG(2)), IS(3, 0, 2),
            YES, KILL, KILL,
        IS(SYS_execveat, 0, 1), YES,                                     // needed once, to start. whatever it starts is locked too
        KILL,
    };
    struct sock_fprog prog = { sizeof rule / sizeof *rule, rule };
    return prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0 && prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog) == 0;
}

pid_t box_start(const App *a, int box_fd) {
    char path[PATH_MAX];
    PATHF(path, "%s/app", a->out);
    int prog = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (prog < 0) return -1;
    fflush(stdout);
    pid_t mine = getpid(), p = fork();
    if (p) { close(prog); return p; }

    prctl(PR_SET_PDEATHSIG, SIGKILL);                                    // if maddis goes, the app goes
    if (getppid() != mine) _exit(97);
    signal(SIGINT, SIG_DFL);
    signal(SIGTERM, SIG_DFL);
    prog = fcntl(prog, F_DUPFD_CLOEXEC, 10);
    box_fd = fcntl(box_fd, F_DUPFD_CLOEXEC, 10);
    if (prog < 0 || box_fd < 0 || dup2(box_fd, BOX_FD) != BOX_FD) _exit(97);
    char *const arg[] = { (char *)a->name, NULL };
    if (!a->guest) {
        if (chdir(a->dir)) _exit(97);
        extern char **environ;
        syscall(SYS_execveat, prog, "", arg, environ, AT_EMPTY_PATH);
        _exit(97);
    }
    setsid();                                                            // it does not get your keyboard
    for (int fd = 0; fd < 3; fd++) close(fd);                            // or your screen
    if (close_range(4, ~0u, CLOSE_RANGE_CLOEXEC)) _exit(97);             // or anything else that is open
    setpriority(PRIO_PROCESS, 0, 10);
    limit(RLIMIT_AS, GUEST_RAM);
    limit(RLIMIT_CORE, 0);
    char *const env[] = { NULL };                                        // or your settings
    if (chdir("/") || !lock_forever()) _exit(97);
    syscall(SYS_execveat, prog, "", arg, env, AT_EMPTY_PATH);
    __builtin_trap();
}
