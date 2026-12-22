// pvstate.h - the rules for handing a preview from the worker thread to the UI thread.
//
// This file has no Windows in it at all: that is the point. The hand-off between the two
// threads is where v2.2 broke (a finished result was thrown away before anyone could
// collect it), and the only way to be sure it works is to write the rules down where they
// can be tested on their own.
#ifndef PVSTATE_H
#define PVSTATE_H

#include <wchar.h>

#define PV_PATH_MAX 520            // a path is never longer than this

// what the pipeline is doing right now
enum { PV_IDLE, PV_DECODING, PV_READY };

typedef struct {
    int busy;                              // a decode is running
    int ready;                             // a finished result is waiting to be collected
    int cancel;                            // the running job should stop (the mouse moved on)
    int has_next;                          // another job is waiting to be started
    unsigned long long gen;                // the generation of the running job
    unsigned long long next_gen;           // the generation of the waiting job
    unsigned long long ready_gen;          // the generation of the result that is waiting
    unsigned long long counter;            // where the next generation comes from
    wchar_t job[PV_PATH_MAX];              // the file being read right now
    wchar_t next[PV_PATH_MAX];             // the file waiting to be read
    wchar_t ready_path[PV_PATH_MAX];       // the file the waiting result belongs to
} PvState;

void pv_init(PvState *st);

// Ask for a file to be read.
// Returns 1 when the worker has to be woken (a new job was queued), 0 when nothing changed.
// It NEVER clears a result that is already waiting - that was fault 1.
int pv_request(PvState *st, const wchar_t *path);

// The worker takes the next job. Returns 1 when there was one.
int pv_take_next(PvState *st, wchar_t *out_path, unsigned long long *out_gen);

// "Is my job still the one we want?" - the worker asks this between the stages of a decode,
// so leaving a file stops the work instead of running it to the end.
int pv_wants(PvState *st, unsigned long long gen);

// The worker finished a job. Returns 1 when the result was accepted and is now waiting.
// A result for a stale generation is dropped.
int pv_finish(PvState *st, unsigned long long gen, int ok);

// The UI takes a finished result. Returns 1 when there was one - exactly once.
int pv_collect(PvState *st, unsigned long long *out_gen);

// what the pipeline is doing, in one word
int pv_state_of(const PvState *st);

#endif   // PVSTATE_H
