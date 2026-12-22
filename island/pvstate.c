// pvstate.c - the rules for handing a preview from the worker thread to the UI thread.
// Plain C, no Windows, no threads: the harness compiles this exact file.

#include "pvstate.h"
#include <string.h>

void pv_init(PvState *st) {
    memset(st, 0, sizeof *st);
}

int pv_request(PvState *st, const wchar_t *path) {
    if (st->busy && wcscmp(st->job, path) == 0) return 0;        // already reading this one
    if (st->has_next && wcscmp(st->next, path) == 0) return 0;    // already waiting for it
    if (st->ready && wcscmp(st->ready_path, path) == 0) return 0; // its result is already waiting
    st->cancel = st->busy;                                        // the one running is not wanted any more
    wcsncpy(st->next, path, PV_PATH_MAX - 1);
    st->next[PV_PATH_MAX - 1] = 0;
    st->next_gen = ++st->counter;
    st->has_next = 1;
    return 1;                                                     // and the worker must be woken
}

int pv_take_next(PvState *st, wchar_t *out_path, unsigned long long *out_gen) {
    if (!st->has_next) return 0;
    wcsncpy(out_path, st->next, PV_PATH_MAX - 1);
    out_path[PV_PATH_MAX - 1] = 0;
    wcsncpy(st->job, out_path, PV_PATH_MAX - 1);
    st->job[PV_PATH_MAX - 1] = 0;
    *out_gen = st->next_gen;
    st->gen = st->next_gen;
    st->has_next = 0;
    st->cancel = 0;
    st->busy = 1;
    return 1;
}

int pv_wants(PvState *st, unsigned long long gen) {
    return st->busy && st->gen == gen && !st->cancel;
}

int pv_finish(PvState *st, unsigned long long gen, int ok) {
    if (!st->busy || st->gen != gen) return 0;      // too late: this job is not the current one
    st->busy = 0;                                    // the job is over, whatever happens
    if (!ok || st->cancel) return 0;                 // nothing to show: it failed, or it was cancelled
    st->ready_gen = gen;
    wcsncpy(st->ready_path, st->job, PV_PATH_MAX - 1);
    st->ready_path[PV_PATH_MAX - 1] = 0;
    st->ready = 1;
    return 1;
}

int pv_collect(PvState *st, unsigned long long *out_gen) {
    if (!st->ready) return 0;
    st->ready = 0;
    if (out_gen) *out_gen = st->ready_gen;
    return 1;
}

int pv_state_of(const PvState *st) {
    if (st->ready) return PV_READY;
    if (st->busy) return PV_DECODING;
    return PV_IDLE;
}
