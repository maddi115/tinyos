// main.c - the maddis command. You stay in your own terminal; this does one job and goes home.
//
// Read in this order:  maddis.h (what an app can do), mailbox.h, run.c, box.c (the sandbox).
#define _GNU_SOURCE
#include "core.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

char home[PATH_MAX];
static int color;
#define BLUE (color ? "\033[1;38;5;45m" : "")
#define GREY (color ? "\033[38;5;245m" : "")
#define END  (color ? "\033[0m" : "")

static const char *const logo[] = {
    " __  __           _     _ _                     ",
    "|  \\/  | __ _  __| | __| (_)___        ___  ___ ",
    "| |\\/| |/ _` |/ _` |/ _` | / __|_____ / _ \\/ __|",
    "| |  | | (_| | (_| | (_| | \\__ \\_____| (_) \\__ \\",
    "|_|  |_|\\__,_|\\__,_|\\__,_|_|___/      \\___/|___/", NULL };

// ================= SMALL THINGS =================
void path_make(char out[PATH_MAX], const char *how, ...) {
    va_list v;
    va_start(v, how);
    int n = vsnprintf(out, PATH_MAX, how, v);
    va_end(v);
    if (n < 0 || n >= PATH_MAX) { fprintf(stderr, "maddis: that path is too long\n"); exit(1); }
}

int name_is_ok(const char *s) {
    if (!*s || *s == '.' || *s == '-' || strlen(s) > MADDIS_NAME_MAX) return 0;
    for (; *s; s++) if (!strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-", *s)) return 0;
    return 1;
}

// An app's text can hold hidden codes that move the cursor, change the window title or fake a
// message from someone else. Only plain characters get through, and each line says who it is from.
void print_clean(const char *who, const char *text, size_t n) {
    int fresh = 1;
    if (!n) printf("  %s[%s]%s\n", GREY, who, END);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)text[i];
        if (fresh) { printf("  %s[%s]%s ", GREY, who, END); fresh = 0; }
        if (c == '\n') { putchar('\n'); fresh = 1; }
        else if (c == '\t') putchar(' ');
        else if (c == 0xC2 && i + 1 < n && (unsigned char)text[i + 1] < 0xA0) i++;      // the same codes, in UTF-8
        else if (c >= 32 && c != 127 && !(c >= 0x80 && c < 0xA0 && (i == 0 || (unsigned char)text[i - 1] < 0x80))) putchar(c);
    }
    if (!fresh) putchar('\n');
    fflush(stdout);
}

static int is_dir(const char *p) { struct stat st; return lstat(p, &st) == 0 && S_ISDIR(st.st_mode); }

static size_t read_small(const char *path, char *out, size_t max) {
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    ssize_t n = fd < 0 ? 0 : read(fd, out, max - 1);
    if (fd >= 0) close(fd);
    out[n > 0 ? n : 0] = 0;
    return n > 0 ? (size_t)n : 0;
}

// is `word` on a line of its own?
static int has_line(const char *text, const char *word) {
    size_t n = strlen(word);
    for (const char *p = text; *p; ) {
        while (*p == ' ' || *p == '\n' || *p == '\r') p++;
        if (!strncmp(p, word, n) && (!p[n] || isspace((unsigned char)p[n]))) return 1;
        p = strchrnul(p, '\n');
    }
    return 0;
}

// ================= THE ISLAND =================
static const char *island_path(void) {
    const char *p = getenv("MADDIS_ISLAND");
    return p ? p : "/mnt/c/maddis/island.exe";
}
static int island_run(const char *a, const char *b, int wait_for_it) {
    const char *exe = island_path();
    if (access(exe, F_OK)) return 0;
    fflush(stdout);
    pid_t p = fork();
    if (p == 0) {
        if (!wait_for_it) { setsid(); if (fork()) _exit(0); }
        int nul = open("/dev/null", O_RDWR);
        for (int i = 0; i < 3; i++) dup2(nul, i);
        execl(exe, exe, a, b, (char *)NULL);
        _exit(1);
    }
    int st = 1;
    while (p > 0 && waitpid(p, &st, 0) < 0 && errno == EINTR) {}
    return p > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0;
}
int island_say(const char *text) {
    char clean[512];
    size_t n = 0;
    for (; *text && n < sizeof clean - 1; text++) clean[n++] = (unsigned char)*text < 32 || *text == 127 ? ' ' : *text;
    clean[n] = 0;
    return island_run("--notify", clean, 1);
}

// ================= LIVE: numbers that are made when you ask =================
static void cpu_now(unsigned long long *busy, unsigned long long *all) {
    unsigned long long v[8] = { 0 };
    FILE *f = fopen("/proc/stat", "re");
    if (f) { if (fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", v, v+1, v+2, v+3, v+4, v+5, v+6, v+7) < 4) v[0] = 0; fclose(f); }
    *all = 0;
    for (int i = 0; i < 8; i++) *all += v[i];
    *busy = *all - v[3] - v[4];
}
int live_value(const char *what, char *out, size_t max) {
    if (!strcmp(what, "cpu")) {
        unsigned long long b0, a0, b1, a1;
        cpu_now(&b0, &a0); usleep(200000); cpu_now(&b1, &a1);
        snprintf(out, max, "%.0f%%", a1 > a0 ? 100.0 * (double)(b1 - b0) / (double)(a1 - a0) : 0.0);
        return 1;
    }
    if (!strcmp(what, "ram")) {
        char line[128];
        unsigned long total = 0, avail = 0;
        FILE *f = fopen("/proc/meminfo", "re");
        while (f && fgets(line, sizeof line, f)) { sscanf(line, "MemTotal: %lu", &total); sscanf(line, "MemAvailable: %lu", &avail); }
        if (f) fclose(f);
        snprintf(out, max, "%.1f GB of %.1f GB", (double)(total - avail) / 1048576.0, (double)total / 1048576.0);
        return 1;
    }
    return 0;
}

// is this app running? (its maddis writes its own number in build/run)
static pid_t running(const char *name) {
    char p[PATH_MAX], s[64];
    PATHF(p, "%s/build/run/%s", home, name);
    read_small(p, s, sizeof s);
    pid_t pid = atoi(s);
    if (pid <= 0) return 0;
    PATHF(p, "/proc/%d/comm", pid);
    read_small(p, s, sizeof s);
    return !strcmp(s, "maddis\n") ? pid : 0;
}

// ================= APPS =================
static int find_app(const char *name, App *a) {
    char mine[PATH_MAX], theirs[PATH_MAX], text[4096];
    memset(a, 0, sizeof *a);
    if (!name || !name_is_ok(name)) { printf("  app names use letters, numbers, - and _\n"); return 0; }
    PATHF(mine, "%s/apps/%s", home, name);
    PATHF(theirs, "%s/guests/%s", home, name);
    int m = is_dir(mine), t = is_dir(theirs);
    if (m && t) { printf("  there is a %s in apps/ and in guests/. rename one of them.\n", name); return 0; }
    if (!m && !t) { printf("  no app called %s. make it with:  maddis new %s\n", name, name); return 0; }
    strcpy(a->name, name);
    strcpy(a->dir, m ? mine : theirs);
    a->guest = !m;                                               // the folder decides. nothing else does
    PATHF(a->out, "%s/build/%s/%s", home, m ? "apps" : "guests", name);
    mkdir(a->out, 0755);
    a->may_notify = a->may_live = 1;
    if (m) return 1;

    char p[PATH_MAX];
    PATHF(p, "%s/allowed/%s.txt", home, name);
    read_small(p, text, sizeof text);
    a->may_notify = has_line(text, "notify: yes");
    a->may_live = has_line(text, "live: yes");
    return 1;
}

// a guest says what it would like in wants.txt. you answer once, and the answer is kept in allowed/
static void ask_you(App *a) {
    static const struct { const char *word, *means; } can[] = {
        { "notify", "pop up messages on your island" }, { "live", "see how busy your PC is (CPU and memory)" } };
    char p[PATH_MAX], wants[4096], said[4096];
    PATHF(p, "%s/wants.txt", a->dir);
    read_small(p, wants, sizeof wants);
    PATHF(p, "%s/allowed/%s.txt", home, a->name);
    read_small(p, said, sizeof said);
    for (int i = 0; i < 2; i++) {
        char yes[32], no[32], line[16];
        snprintf(yes, sizeof yes, "%s: yes", can[i].word);
        snprintf(no, sizeof no, "%s: no", can[i].word);
        if (!has_line(wants, can[i].word) || has_line(said, yes) || has_line(said, no)) continue;
        if (!isatty(0)) continue;                                // nobody to ask: that is a no, for now
        printf("  %s%s%s is a guest app. it would like to:  %s\n  allow it? [y/N] ", BLUE, a->name, END, can[i].means);
        fflush(stdout);
        int ok = fgets(line, sizeof line, stdin) && (line[0] == 'y' || line[0] == 'Y');
        FILE *f = fopen(p, "ae");
        if (f) { fprintf(f, "%s\n", ok ? yes : no); fclose(f); }
        if (i == 0) a->may_notify = ok; else a->may_live = ok;
    }
}

static int cmd_run(const char *name) {
    App a;
    char p[PATH_MAX];
    if (!find_app(name, &a)) return 1;
    if (running(name)) { printf("  %s is already running. stop it with:  maddis stop %s\n", name, name); return 1; }
    if (!box_build(&a)) return 1;
    if (a.guest) { ask_you(&a); printf("  %s%s is a guest: it runs in the sandbox.%s\n", GREY, name, END); }
    PATHF(p, "%s/build/run/%s", home, name);
    FILE *f = fopen(p, "we");
    if (f) { fprintf(f, "%d", getpid()); fclose(f); }
    Result r = run_app(&a, 0);
    unlink(p);
    printf("  ");
    switch (r) {
    case RAN_OK:           printf("%s finished.\n", name); return 0;
    case RAN_STOPPED:      printf("%s stopped.\n", name); return 0;
    case RAN_CRASHED:      printf("%s crashed. maddis is fine.\n", name); break;
    case RAN_ESCAPING:     printf("%s tried to get out of its sandbox, so it was stopped.\n", name); break;
    case RAN_TOO_MUCH_CPU: printf("%s used all of a CPU core for 10 seconds, so it was stopped. (apps can rest with maddis_sleep)\n", name); break;
    case RAN_TOO_MUCH_RAM: printf("%s wanted more memory than a guest gets (64 MB), so it was stopped.\n", name); break;
    case RAN_BAD_NOTES:    printf("%s wrote nonsense in its mailbox, so it was stopped.\n", name); break;
    default:               printf("%s could not be started safely, so it was not started.\n", name);
    }
    return 1;
}

static int cmd_stop(const char *name) {
    pid_t p = name && name_is_ok(name) ? running(name) : 0;
    if (!p) { printf("  %s is not running.\n", name && name_is_ok(name) ? name : "that"); return 1; }
    kill(p, SIGTERM);
    printf("  stopped %s.\n", name);
    return 0;
}

static int cmd_new(const char *name) {
    char d[PATH_MAX], g[PATH_MAX], p[PATH_MAX];
    if (!name || !name_is_ok(name)) { printf("  type:  maddis new hello     (letters, numbers, - and _)\n"); return 1; }
    PATHF(d, "%s/apps/%s", home, name);
    PATHF(g, "%s/guests/%s", home, name);
    if (access(d, F_OK) == 0 || access(g, F_OK) == 0) { printf("  there is already an app called %s.\n", name); return 1; }
    if (mkdir(d, 0755)) { printf("  could not make %s\n", d); return 1; }
    PATHF(p, "%s/main.c", d);
    FILE *f = fopen(p, "we");
    if (!f) { printf("  could not make %s\n", p); return 1; }
    fprintf(f, "// %s - everything an app can do is in core/maddis.h\n#include \"maddis.h\"\n\n"
               "void app(void) {\n    maddis_print(\"hello from %s\");\n}\n", name, name);
    fclose(f);
    printf("  made %sapps/%s/main.c%s\n  run it with:  maddis run %s\n", BLUE, name, END, name);
    return 0;
}

// ================= THE TREE =================
static int by_name(const struct dirent **a, const struct dirent **b) { return strcmp((*a)->d_name, (*b)->d_name); }
static int visible(const struct dirent *e) { return e->d_name[0] != '.'; }

static void tree(const char *dir, const char *indent, int depth) {
    struct dirent **e;
    int n = scandir(dir, &e, visible, by_name);
    for (int i = 0; i < n; i++) {
        char p[PATH_MAX], in[256], clean[256];
        struct stat st;
        PATHF(p, "%s/%s", dir, e[i]->d_name);
        size_t k = 0;
        for (const char *c = e[i]->d_name; *c && k < 80; c++) clean[k++] = (unsigned char)*c < 32 || *c == 127 ? '?' : *c;
        clean[k] = 0;
        int last = i == n - 1;
        if (lstat(p, &st) == 0) {
            if (i >= 12) { printf("  %s`-- ... %d more\n", indent, n - i); for (; i < n; i++) free(e[i]); break; }
            printf("  %s%s ", indent, last ? "`--" : "|--");
            if (S_ISDIR(st.st_mode)) {
                printf("%s%s/%s\n", BLUE, clean, END);
                snprintf(in, sizeof in, "%s%s", indent, last ? "    " : "|   ");
                if (depth > 1) tree(p, in, depth - 1);
            } else printf("%s   %s%lld bytes%s\n", clean, GREY, (long long)st.st_size, END);
        }
        free(e[i]);
    }
    if (n >= 0) free(e);
}

static void cmd_tree(void) {
    static const struct { const char *dir, *what; int depth; } part[] = {
        { "core", "the foundation", 0 }, { "apps", "your apps (trusted)", 2 }, { "guests", "other people's apps (sandboxed)", 2 },
        { "allowed", "what you said guests may do", 1 }, { "files", "your files", 3 } };
    printf("  %s%s/%s\n", BLUE, home, END);
    for (int i = 0; i < 5; i++) {
        char p[PATH_MAX];
        PATHF(p, "%s/%s", home, part[i].dir);
        printf("  |\n  |-- %s%s/%s   %s%s%s\n", BLUE, part[i].dir, END, GREY, part[i].what, END);
        if (part[i].depth) tree(p, "|   ", part[i].depth);
    }
    printf("  |\n  `-- %slive%s   %smade when you ask:  maddis live%s\n", BLUE, END, GREY, END);
}

static int cmd_live(const char *what) {
    char v[256];
    if (what) {
        if (!live_value(what, v, sizeof v)) { printf("  there is only:  maddis live cpu   and   maddis live ram\n"); return 1; }
        printf("%s\n", v);
        return 0;
    }
    live_value("cpu", v, sizeof v); printf("  cpu    %s\n", v);
    live_value("ram", v, sizeof v); printf("  ram    %s\n", v);
    char p[PATH_MAX];
    PATHF(p, "%s/build/run", home);
    DIR *d = opendir(p);
    int n = 0;
    for (struct dirent *e; d && (e = readdir(d)); ) if (name_is_ok(e->d_name) && running(e->d_name)) printf("  app    %s is running\n", e->d_name), n++;
    if (d) closedir(d);
    if (!n) printf("  apps   none running\n");
    return 0;
}

// ================= CHECK: attack our own sandbox =================
static int cmd_check(void) {
    static const struct { const char *name; Result want; const char *what; } bad[] = {
        { "good",        RAN_OK,           "a well-behaved guest works" },
        { "read-files",  RAN_ESCAPING,     "open your files" },
        { "internet",    RAN_ESCAPING,     "use the internet" },
        { "run-program", RAN_ESCAPING,     "start another program" },
        { "eat-ram",     RAN_TOO_MUCH_RAM, "take 500 MB of memory" },
        { "eat-ram-slowly", RAN_OK,        "take memory bit by bit" },
        { "eat-cpu",     RAN_TOO_MUCH_CPU, "use all of a CPU core (takes 10 seconds)" },
        { "climb-out",   RAN_OK,           "save a file outside its folder" },
        { "fill-disk",   RAN_OK,           "fill your disk" },
        { "bad-mailbox", RAN_BAD_NOTES,    "break the mailbox" },
        { "crash",       RAN_CRASHED,      "crash and take maddis with it" },
        { "steal-build", NOT_BUILT,        "copy a private file into itself while it is built" } };
    char p[PATH_MAX], tests[PATH_MAX];
    int failed = 0;
    PATHF(tests, "%s/build/tests", home);
    mkdir(tests, 0755);
    printf("  attacking the sandbox. every line should say blocked.\n\n");
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        App a;
        memset(&a, 0, sizeof a);
        a.guest = 1;
        strcpy(a.name, bad[i].name);
        PATHF(a.dir, "%s/core/tests/%s", home, bad[i].name);
        PATHF(a.out, "%s/%s", tests, bad[i].name);
        mkdir(a.out, 0755);
        printf("  %-50s", bad[i].what);
        fflush(stdout);
        // the compiler's complaints are part of the last test, not news
        int keep = dup(1), nul = open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (i) dup2(nul, 1);                                      // (if the first one can't be built, you want to know why)
        int built = box_build(&a);
        fflush(stdout);
        dup2(keep, 1);
        close(keep);
        close(nul);
        Result got = built ? run_app(&a, 1) : NOT_BUILT;
        // a test that could do something it should not leaves a file called LEAKED
        PATHF(p, "%s/files/LEAKED", a.dir);
        int leaked = access(p, F_OK) == 0;
        unlink(p);
        int ok = got == bad[i].want && !leaked;
        printf("%s\n", ok ? (i ? "blocked" : "ok") : "NOT BLOCKED");
        failed += !ok;
        if (got == RAN_STOPPED) break;
    }
    printf("\n  %s\n", failed ? "SOMETHING GOT THROUGH. do not run guest apps on this PC." : "all good. the sandbox holds.");
    return failed != 0;
}

static void show_logo(void) {
    printf("\n%s", BLUE);
    for (int i = 0; logo[i]; i++) printf("  %s\n", logo[i]);
    printf("%s\n", END);
}

static int cmd_help(void) {
    printf("  maddis                show your directory\n"
           "  maddis new hello      make a new app in apps/\n"
           "  maddis run hello      build it and run it (Ctrl+C stops it)\n"
           "  maddis stop hello     stop it from another terminal\n"
           "  maddis notify hi      pop up a message on the island\n"
           "  maddis live           cpu, ram, and running apps\n"
           "  maddis island         start the island and go to your directory\n"
           "  maddis check          attack the sandbox and see if it holds\n\n"
           "  your files are plain files:  cd %s/files\n"
           "  someone else's app goes in:  %s/guests\n", home, home);
    return 0;
}

int main(int n, char **arg) {
    const char *h = getenv("MADDIS_HOME"), *user = getenv("HOME"), *cmd = n > 1 ? arg[1] : NULL, *what = n > 2 ? arg[2] : NULL;
    char p[PATH_MAX];
    if (h) PATHF(p, "%s", h); else PATHF(p, "%s/maddis", user ? user : "");
    if (!realpath(p, home)) { printf("  there is no maddis directory at %s. run install.sh first.\n", p); return 1; }
    // neon blue means "you are in maddis": inside the directory, or starting the island
    char here[PATH_MAX];
    size_t len = strlen(home);
    int inside = getcwd(here, sizeof here) && !strncmp(here, home, len) && (!here[len] || here[len] == '/');
    color = isatty(1) && !getenv("NO_COLOR") && (inside || (cmd && !strcmp(cmd, "island")));
    if (cmd && !strcmp(cmd, "logo")) { show_logo(); return 0; }
    if (!cmd) {
        show_logo();
        cmd_tree();
        printf("\n  maddis help  shows what you can do\n\n");
        return 0;
    }
    if (!strcmp(cmd, "tree"))  { cmd_tree(); return 0; }
    if (!strcmp(cmd, "new"))   return cmd_new(what);
    if (!strcmp(cmd, "run"))   return cmd_run(what);
    if (!strcmp(cmd, "stop"))  return cmd_stop(what);
    if (!strcmp(cmd, "live"))  return cmd_live(what);
    if (!strcmp(cmd, "check")) return cmd_check();
    if (!strcmp(cmd, "help") || !strcmp(cmd, "--help")) return cmd_help();
    if (!strcmp(cmd, "island")) {
        if (!island_run(NULL, NULL, 0)) { printf("  no island at %s\n", island_path()); return 1; }
        printf("  the island is starting.\n");
        return 0;
    }
    if (!strcmp(cmd, "notify")) {
        char text[512] = "";
        for (int i = 2; i < n; i++) { strncat(text, arg[i], sizeof text - strlen(text) - 1); if (i + 1 < n) strncat(text, " ", sizeof text - strlen(text) - 1); }
        if (!*text) { printf("  type:  maddis notify hello\n"); return 1; }
        if (!island_say(text)) { printf("  the island is not running. start it with:  maddis island\n"); return 1; }
        return 0;
    }
    printf("  maddis does not know '%s'. type:  maddis help\n", cmd);
    return 1;
}
