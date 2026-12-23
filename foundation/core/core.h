// core.h - what the parts of the foundation share.
#ifndef CORE_H
#define CORE_H
#include "mailbox.h"
#include <limits.h>
#include <sys/types.h>

// where an app lives decides how much it is trusted
typedef struct {
    char name[MADDIS_NAME_MAX + 1];
    char dir[PATH_MAX];                 // its folder
    char out[PATH_MAX];                 // the folder its finished program goes in
    int  guest;                         // 1 = always sandboxed
    int  may_notify, may_live;          // guests: what you said yes to
} App;

typedef enum { RAN_OK, RAN_ERROR, RAN_CRASHED, RAN_ESCAPING, RAN_TOO_MUCH_CPU, RAN_TOO_MUCH_RAM, RAN_BAD_NOTES, RAN_STOPPED, NOT_BUILT } Result;

extern char home[PATH_MAX];             // ~/maddis
#define PATHF(out, ...) path_make(out, __VA_ARGS__)
void path_make(char out[PATH_MAX], const char *how, ...);
int  name_is_ok(const char *s);         // letters, numbers, . - _ and it does not start with a dot
void print_clean(const char *who, const char *text, size_t n);    // text from an app, with nothing in it that can trick the terminal

// box.c - the sandbox
int  box_build(const App *a);           // compile it: 1 = there is a program now
pid_t box_start(const App *a, int box_fd);    // start it, locked if it is a guest

// run.c - the mailbox
Result run_app(const App *a, int quiet);

// main.c
int  island_say(const char *text);      // 1 = handed to the island
int  live_value(const char *what, char *out, size_t max);
#endif
