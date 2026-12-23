// mailbox.h - the memory an app and maddis share. This is the whole connection between them.
//
// The app fills the next slot and moves `head`. maddis does the job and moves `tail`.
// Jobs that need an answer get it in `reply`, and `replies` goes up by one.
//
// A guest can write anything it likes in here, so maddis never trusts it: see run.c.
#ifndef MAILBOX_H
#define MAILBOX_H
#include "maddis.h"

#define BOX_FD    3                     // the app finds the mailbox here
#define BOX_SLOTS 8

enum { OP_PRINT = 1, OP_WRITE, OP_READ, OP_DELETE, OP_LIST, OP_NOTIFY, OP_LIVE };   // PRINT is the only one with no answer

typedef struct {
    unsigned op, len;
    char name[64];
    char data[MADDIS_FILE_MAX];
} Slot;

typedef struct {
    unsigned head, tail;                // notes left, notes done
    unsigned replies;                   // answers given
    unsigned core_asleep;               // 1 = ring the bell after leaving a note
    unsigned started;                   // 1 = the app got as far as its first line
    Slot slot[BOX_SLOTS];
    struct { int result; unsigned len; char data[MADDIS_FILE_MAX]; } reply;
} Mailbox;

#endif
