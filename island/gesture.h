// gesture.h - the two rules that decide what the island does with your mouse:
//             when a drag starts, and when the island closes.
//
// Plain C, no Windows: the harness compiles this exact file, so the rules can be
// checked without a screen. Same idea as pvstate.c - the part that is easy to get
// wrong is the part that gets tested.
#ifndef GESTURE_H
#define GESTURE_H

// ---------- the drag: press a file, move, and it lifts off ----------
#define GR_SLOP 4              // how far the pointer may travel before it is a drag

typedef struct {
    int armed;                 // the button went down on a file row
    int dragging;              // the drag has started
    int sx, sy;                // where the press happened (screen pixels)
    int mx, my;                // where the pointer is now
    int section;               // the file the drag carries (the one under the pointer)
    int row;
} Gesture;

void gr_init(Gesture *g);
void gr_press(Gesture *g, int x, int y, int section, int row);
int  gr_move(Gesture *g, int x, int y);        // 1 = the drag starts right now
void gr_release(Gesture *g);

// The one file a drag carries: the row the pointer went down on, never the selection.
// Returns 1 when there is a file to carry.
int  gr_payload(const Gesture *g, int *section, int *row);

// ---------- the island: it stays, but it goes quiet when you are away ----------
#define GR_HOT_H 12            // the hotspot: this tall, at the top of the screen
#define GR_HOT_W 560           // ...and this wide, in the middle
#define GR_HOT_DWELL 0.12f     // the pointer has to rest there before it wakes the island
#define GR_IDLE 3.0f           // seconds of the pointer being away before it dims
#define GR_DIM 0.35f           // how dim it gets when you are away
#define GR_LIGHT 0.25f         // seconds to brighten or to dim

typedef struct {
    int awake;                 // 1 = lit, 0 = dimmed
    float bright;              // 1 = full, GR_DIM = dimmed
    float goal;                // where the brightness is going
    float leave_at;            // when it dims
    float hot_since;           // when the pointer arrived in the hotspot (-1 = not there)
} Island;

void isl_init(Island *s);

// How bright should the island be? Call this every frame.
//   over     = the pointer is on the island (the pill, the panel, the card, the menu)
//   hot      = the pointer is in the hotspot at the top of the screen
//   suppress = something must keep it lit (a drag, a menu, a message)
// Returns 1 when the island is lit.
int  isl_update(Island *s, int over, int hot, int suppress, float now);

// Move the brightness along. dt is the time since the last frame.
void isl_tick(Island *s, float dt);

// Is this point in the hotspot? (the top of the screen, in the middle)
int  isl_hot(int x, int y, int screen_w);

#endif   // GESTURE_H
