// gesture.c - the rules for the drag and for the island's own life.
// Plain C, no Windows, no threads: the harness compiles this exact file.

#include "gesture.h"
#include <string.h>

// =====================================================================
// THE DRAG: press a file row and move, and the file lifts off
// =====================================================================

void gr_init(Gesture *g) {
    memset(g, 0, sizeof *g);
}

void gr_press(Gesture *g, int x, int y, int section, int row) {
    if (g->dragging) return;              // a drag is already on its way: this press is ignored
    g->armed = 1;
    g->dragging = 0;
    g->sx = g->mx = x;
    g->sy = g->my = y;
    g->section = section;
    g->row = row;
}

int gr_payload(const Gesture *g, int *section, int *row) {
    if (section) *section = g->section;
    if (row) *row = g->row;
    return g->armed || g->dragging;
}

int gr_move(Gesture *g, int x, int y) {
    g->mx = x;
    g->my = y;
    if (!g->armed || g->dragging) return 0;         // not pressed, or already dragging
    int dx = x - g->sx, dy = y - g->sy;
    if (dx * dx + dy * dy <= GR_SLOP * GR_SLOP) return 0;   // still a click
    g->dragging = 1;
    return 1;
}

void gr_release(Gesture *g) {
    g->armed = 0;
    g->dragging = 0;
}

// =====================================================================
// THE ISLAND: it opens when you reach for it, and goes away when you leave
// =====================================================================

void isl_init(Island *s) {
    memset(s, 0, sizeof *s);
    s->awake = 1;                // it starts lit: the program is here
    s->bright = 1.0f;
    s->goal = 1.0f;
    s->leave_at = GR_IDLE;       // and it does not dim straight away
    s->hot_since = -1;
}

int isl_update(Island *s, int over, int hot, int suppress, float now) {
    if (over || suppress) {
        s->awake = 1;                                // you are on it, or something holds it
        s->leave_at = now + GR_IDLE;
    } else if (hot) {
        if (s->hot_since < 0) s->hot_since = now;    // the pointer just arrived at the top of the screen
        if (now - s->hot_since >= GR_HOT_DWELL) {    // and it rests there: the island wakes up
            s->awake = 1;
            s->leave_at = now + GR_IDLE;
        }
    } else {
        s->hot_since = -1;
        if (now >= s->leave_at) s->awake = 0;        // away for long enough: it dims
    }
    s->goal = s->awake ? 1.0f : GR_DIM;
    return s->awake;
}

void isl_tick(Island *s, float dt) {
    if (s->bright < s->goal) {
        s->bright += dt / GR_LIGHT;
        if (s->bright > s->goal) s->bright = s->goal;
    } else if (s->bright > s->goal) {
        s->bright -= dt / GR_LIGHT;
        if (s->bright < s->goal) s->bright = s->goal;
    }
    if (s->bright < 0) s->bright = 0;
    if (s->bright > 1) s->bright = 1;
}

int isl_hot(int x, int y, int screen_w) {
    if (y < 0 || y >= GR_HOT_H) return 0;           // only the very top of the screen
    int half = GR_HOT_W / 2;
    int cx = screen_w / 2;
    return x >= cx - half && x < cx + half;          // and only in the middle
}
