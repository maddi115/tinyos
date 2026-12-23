// island.h - the shared vocabulary: the constants, the types, the palette, the state
#ifndef ISLAND_H
#define ISLAND_H

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <objidl.h>               // (needed by gdiplus.h)
#include <objbase.h>              // CoTaskMemFree
#include <gdiplus.h>              // Windows' picture loader (for dot.png)
#include <shlobj.h>               // where Downloads, Pictures\Screenshots and your home folder really are
#include <shellapi.h>             // opening a file, and dropping files on the island
#include <shobjidl.h>              // IShellItemImageFactory: the same thumbnails Explorer shows
#include "gesture.h"               // the drag, and the island's own life (plain C, no Windows)
#include <math.h>
#include <string.h>
#include <wchar.h>

#define W 1080                   // the invisible canvas: the pill in the middle, room for a preview card on each side
#define MSG_MAX_W 640            // a message is never wider than this
#define TOP 6                    // the pill hangs from the top, like the real Dynamic Island
#define PORT 4444
#define MAX_MSG 480
#define MAX_LINES 8
#define SHOW_SECONDS 5.0f        // how long a message stays open
#define MSG_MAX_H 160            // a message is never taller than this

// ---------- the file panel (open while your mouse is over the island) ----------
#define ISLAND_VERSION L"3.3"
#define SECTIONS 3               // Downloads, Screenshots, home
#define PER_PAGE 13              // newest files shown per folder
#define KEEP 256                 // newest files remembered per folder (so you can page back)
#define PANEL_W 460              // how wide the island gets while the panel is open
#define ROW_H 20
#define HEAD_H 26
#define FOOT_H 24
#define LEAVE_GRACE 0.35f        // seconds the panel stays open after the mouse leaves

// ---------- the right-click menu: the same actions, on the mouse ----------
#define MENU_W 168              // how wide the menu is
#define MENU_ROW 22             // how tall each of its rows is
#define MENU_PAD 4              // space above the first row and below the last
#define MENU_H (MENU_ITEMS * MENU_ROW + 2 * MENU_PAD)
enum { MI_OPEN, MI_COPY, MI_CUT, MI_PASTE, MI_DELETE, MI_SELECT_ALL, MI_QUIT };
#define MENU_ITEMS 7
#define RESCAN_SECONDS 5.0f      // how often the folders are read again while the panel is open

// ---------- the preview card (shows up when you rest on a file) ----------
#define PREVIEW 300              // the card is 300 x 300
#define PREVIEW_PAD 8            // space between the card's edge and its picture
#define PREVIEW_CACHE 8          // how many previews stay in memory
#define PREVIEW_DWELL 0.12f      // seconds the mouse must rest on a row before the card appears
#define PREVIEW_GAP 18           // the card sits this far to the right of the pointer
#define PREVIEW_TEXT_BYTES 4096  // how much of a .txt file we read
#define PREVIEW_TEXT_CHARS 2048

// ---------- your folders ----------
typedef struct { wchar_t name[MAX_PATH]; unsigned long long size; FILETIME when; } Entry;

// a panel_rescan rebuilds the lists, so what was selected has to be found again afterwards
typedef struct { int s; wchar_t name[MAX_PATH]; FILETIME when; } SelKeep;
// (panel_rescan() sits next to panel_scan_all(), further down: it reads the folders and keeps the selection)

// what kind of preview a file can get (the card itself is defined further down; the clipboard needs this much)
enum { PV_NONE, PV_IMAGE, PV_VIDEO, PV_TEXT };
#define GDI(c) RGB((int)(c)[0], (int)(c)[1], (int)(c)[2])   // the same color, for Windows' own text drawing

// ---------- your picture (dot.png), shrunk once into a small square ----------
#define ICON 64

// what is under this point of the window?
enum { HIT_NONE, HIT_PILL, HIT_PANEL, HIT_FILE, HIT_PREV, HIT_NEXT, HIT_SHOT };

// the screenshot button, just right of your picture in the pill
#define SHOT_W 20
#define SHOT_H 20
typedef struct { int kind, section, row; } Hit;

typedef struct {
    int used;
    int kind;                                   // PV_IMAGE, PV_VIDEO or PV_TEXT
    int loading;                                // 1 = the file is still being read (the card shows its name)
    int failed;                                 // 1 = the file could not be read
    wchar_t path[MAX_PATH * 2];
    FILETIME when;                              // the file's date, so an edited file is read again
    int w, h;                                   // the picture's size inside the card (0 = no picture)
    int premul;                                 // the picture's colors already include its transparency
    unsigned char img[PREVIEW * PREVIEW * 4];   // 0xAARRGGBB
    wchar_t text[PREVIEW_TEXT_CHARS + 1];       // the start of a .txt file
    unsigned long long stamp;                   // when we last used it (the oldest one is thrown away first)
} Preview;
extern HWND win;
extern HDC canvas;
extern unsigned *px;
extern HFONT font, mono, font_row, font_head, font_foot;
extern HFONT font_pv, font_badge;
extern int H;
extern int screen_w, screen_h;
extern int rows_per_page;
extern float pill_w, pill_h, goal_w, goal_h, speed_w, speed_h;
extern float text_fade, clock_t_, msg_w, msg_h, close_at;

// ---------- v3: the real clock, the frozen pulse, and the frame counters ----------
extern float pulse_t_;         // the pulse's own clock. It stops when the island dims,
                                // so the island can sit still instead of animating for ever.
extern int frame_count;        // how many frames we have drawn
extern float frame_ms;         // how long our own drawing took on the last frame
extern float upload_ms;        // how long the hand-off to Windows took
extern unsigned content_rev;   // goes up every time something VISIBLE changes
extern int win_x, win_y;           // where the window sits on the screen (the upload needs it)
extern int hud_on;               // F3 turns the debug numbers on
extern int upload_kb;            // how many KB we handed to Windows on the last frame
extern int skipped_frames;       // how many frames we did NOT draw because nothing changed
extern int hud_fps;               // how many frames a second we are actually drawing
void app_content_changed(void); // ...so the idle detector knows a redraw is needed
extern wchar_t *lines[MAX_LINES];
extern int line_count, line_h;
extern float panel_h, panel_goal, panel_speed, panel_fade;
extern int mouse_x, mouse_y;
extern Entry files[SECTIONS][KEEP];
extern int file_count[SECTIONS], page[SECTIONS], folder_ok[SECTIONS];
extern wchar_t folder[SECTIONS][MAX_PATH];
extern const wchar_t *const section_name[SECTIONS];
extern wchar_t status[128];
extern float status_until;
extern unsigned char sel[SECTIONS][KEEP];
extern int sel_count;
extern int sel_last_s, sel_last_row;
extern int connected, connecting, wait_ticks;
extern float icon[ICON * ICON][4];
extern int have_icon;
extern int menu_open, menu_x, menu_y, menu_hover, menu_paste_ok;
extern float island_bright;      // the island's own brightness: it dims when you are away
extern int drag_active;          // a file is on its way out of the island
extern wchar_t drag_name[128];   // what is being dragged
extern int pv_x, pv_y;
extern float preview_fade;
extern Preview *pv_cur;
int panel_is_selected(int s, int idx);
void panel_select_clear(void);
void panel_select_only(int s, int idx);
void panel_select_toggle(int s, int idx);
void panel_select_range(int s, int a, int b);
void panel_select_page(int s);
float app_clampf(float v, float lo, float hi);
void app_icon_at(float u, float v, float out[4]);
void panel_find_folder(int s, const KNOWNFOLDERID *id, const wchar_t *under_home);
int panel_page_count(int s);
void panel_rescan(void);
float panel_full_h(void);
Preview *preview_request(int s, int idx);              // the cached picture, or start reading it
Preview *preview_poll(void);                            // a picture that finished in the background
float panel_shot_x(void);                       // where the screenshot button sits this frame
int actions_take_screenshot(void);              // the whole screen, saved into your Screenshots folder
float panel_top(void);
float panel_section_top(int s);
void panel_turn_page(int s, int delta);
Hit panel_hit_test(int mx, int my);
int panel_section_at(int my);
void panel_file_path(int s, int idx, wchar_t *out);
void actions_open(int s, int idx);
void app_status(const wchar_t *text);
void actions_files_dropped(HDROP drop);
int menu_item_at(int mx, int my);
int menu_item_enabled(int item);
void menu_close(void);
void actions_open_first_selected(void);
void menu_run(int item, int s);
int actions_clipboard_put(int cut);
int actions_clipboard_paste(int s);
int actions_clipboard_has(void);
void menu_open_at(int mx, int my);
int actions_delete_selected(void);
int preview_kind_of(const wchar_t *name);
void preview_init(void);                       // start the worker that reads the previews
void preview_shutdown(void);                   // stop it again
void preview_place(int mx, int my);
void panel_fmt_size(wchar_t *out, size_t n, unsigned long long bytes);
void panel_fmt_age(wchar_t *out, size_t n, FILETIME when);
void draw_init(void);                          // the layer the panel's words are kept in (once, at startup)
int  draw_needed(void);                        // 1 = the next frame would look different from the one on screen
void draw_frame(void);
double app_now_ms(void);                       // the exact clock (GetTickCount64 only moves every ~16 ms)
int  oledrag_run(const wchar_t *path);          // drag a file out; comes back when it is over
extern wchar_t stats_text[96];                  // the CPU and memory numbers in the pill
extern int stats_rev;                           // goes up when they change

#endif   // ISLAND_H
