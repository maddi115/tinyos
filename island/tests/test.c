// the island's logic, compiled on Linux and run against the real source files
// pvstate.c is compiled as the REAL file (not a copy) - it is plain C with no Windows.
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <stddef.h>
#include "pvstate.h"
#include "gesture.h"

typedef unsigned long long ULONGLONG;
typedef struct { unsigned int dwLowDateTime; unsigned int dwHighDateTime; } FILETIME;
typedef union { struct { unsigned int LowPart; unsigned int HighPart; }; unsigned long long QuadPart; } ULARGE_INTEGER;
typedef struct { unsigned short wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; } SYSTEMTIME;
#define MAX_PATH 260
#define S_OK 0

static int CompareFileTime(const FILETIME *a, const FILETIME *b) {
    unsigned long long x = ((unsigned long long)a->dwHighDateTime << 32) | a->dwLowDateTime;
    unsigned long long y = ((unsigned long long)b->dwHighDateTime << 32) | b->dwLowDateTime;
    return x < y ? -1 : x > y ? 1 : 0;
}
static FILETIME fake_now;
static void GetSystemTimeAsFileTime(FILETIME *t) { *t = fake_now; }
static void FileTimeToSystemTime(const FILETIME *t, SYSTEMTIME *st) {
    (void)t; memset(st, 0, sizeof *st); st->wMonth = 12; st->wDay = 21; st->wYear = 2026;
}
#define W 1080                   // the invisible canvas: the pill in the middle, room for a preview card on each side
#define TOP 6                    // the pill hangs from the top, like the real Dynamic Island
#define ISLAND_VERSION L"3.2"
#define SECTIONS 3               // Downloads, Screenshots, home
#define PER_PAGE 13              // newest files shown per folder
#define KEEP 256                 // newest files remembered per folder (so you can page back)
#define PANEL_W 460              // how wide the island gets while the panel is open
#define ROW_H 20
#define HEAD_H 26
#define FOOT_H 24
#define PREVIEW 300              // the card is 300 x 300
#define PREVIEW_PAD 8            // space between the card's edge and its picture
#define PREVIEW_CACHE 8          // how many previews stay in memory
#define PREVIEW_GAP 18           // the card sits this far to the right of the pointer
#define PREVIEW_TEXT_CHARS 2048
#define SHOT_W 20
#define SHOT_H 20
enum { HIT_NONE, HIT_PILL, HIT_PANEL, HIT_FILE, HIT_PREV, HIT_NEXT, HIT_SHOT };
enum { PV_NONE, PV_IMAGE, PV_VIDEO, PV_TEXT };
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
typedef struct { wchar_t name[MAX_PATH]; unsigned long long size; FILETIME when; } Entry;
typedef struct { int kind, section, row; } Hit;

static int rows_per_page = PER_PAGE;
static int H = 180;
static int win_x = 0, screen_w = 1920;

static float pill_w = 36, pill_h = 36, goal_w, goal_h, speed_w = 0, speed_h = 0;
static float text_fade = 0, clock_t_ = 0, msg_w = 290, msg_h = 46, close_at = 0;
static int big = 0, panel_open = 0;
static float panel_h = 0, panel_goal = 0, panel_speed = 0, panel_fade = 0;
static int mouse_x = -1, mouse_y = -1;

static Entry files[SECTIONS][KEEP];
static int file_count[SECTIONS], page[SECTIONS], folder_ok[SECTIONS];
static wchar_t folder[SECTIONS][MAX_PATH];
static const wchar_t *const section_name[SECTIONS] = { L"Downloads", L"Screenshots", L"Home" };

static unsigned char sel[SECTIONS][KEEP];
static int sel_count = 0, sel_last_s = -1, sel_last_row = -1;

static Preview previews[PREVIEW_CACHE];
static unsigned long long preview_clock = 0;
static int pv_x = 0, pv_y = 0;
static Preview *pv_cur = NULL;            // the preview being shown (the cache never throws this one away)

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

// v3: the real island.c has this. The tests only need it to link.
unsigned content_rev = 0;
void app_content_changed(void) { content_rev++; }
static void panel_add_entry(int s, const wchar_t *name, unsigned long long size, FILETIME when);
int panel_page_count(int s);
void panel_turn_page(int s, int delta);
Hit panel_hit_test(int mx, int my);
int panel_section_at(int my);
float panel_full_h(void);
float panel_top(void);
float panel_section_top(int s);
void panel_fmt_size(wchar_t *out, size_t n, unsigned long long bytes);
void panel_fmt_age(wchar_t *out, size_t n, FILETIME when);
int panel_is_selected(int s, int idx);
void panel_select_clear(void);
static void panel_select_set(int s, int idx, int on);
void panel_select_only(int s, int idx);
void panel_select_toggle(int s, int idx);
void panel_select_range(int s, int a, int b);
void panel_select_page(int s);
static int preview_ends_ci(const wchar_t *name, const wchar_t *ext);
int preview_kind_of(const wchar_t *name);
static void preview_clear(Preview *pv);
static Preview *preview_find(const wchar_t *path, FILETIME when);
static Preview *preview_slot(void);
void preview_place(int mx, int my);
static void app_set_goal(void);
float panel_shot_x(void);

static void panel_add_entry(int s, const wchar_t *name, unsigned long long size, FILETIME when) {
    int n = file_count[s];
    if (n == KEEP) {
        if (CompareFileTime(&when, &files[s][n - 1].when) <= 0) return;   // older than everything we keep
        n--;                                                             // forget the oldest one
    } else file_count[s] = n + 1;                                        // n = the new, still empty, last place
    int i = n;
    while (i > 0 && CompareFileTime(&files[s][i - 1].when, &when) < 0) { files[s][i] = files[s][i - 1]; i--; }
    wcsncpy(files[s][i].name, name, MAX_PATH - 1);
    files[s][i].name[MAX_PATH - 1] = 0;
    files[s][i].size = size;
    files[s][i].when = when;
}
int panel_page_count(int s) { return (file_count[s] + rows_per_page - 1) / rows_per_page; }
void panel_turn_page(int s, int delta) {
    int pages = panel_page_count(s);
    if (pages < 1) return;
    page[s] += delta;
    if (page[s] < 0) page[s] = 0;
    if (page[s] >= pages) page[s] = pages - 1;
    app_content_changed();
}
Hit panel_hit_test(int mx, int my) {
    Hit h = { HIT_NONE, 0, 0 };
    float cx = W / 2.0f, left = cx - pill_w / 2, right = cx + pill_w / 2;
    float box_h = pill_h + (panel_h > 0.5f ? panel_h + 6 : 0);
    if (mx < left || mx >= right || my < TOP || my >= TOP + box_h) return h;   // not on the island
    if (my < TOP + pill_h) {
        float sx = panel_shot_x(), sy = TOP + pill_h / 2.0f - SHOT_H / 2.0f;
        if (mx >= sx && mx < sx + SHOT_W && my >= sy && my < sy + SHOT_H) { h.kind = HIT_SHOT; return h; }
        h.kind = HIT_PILL;
        return h;
    }
    h.kind = HIT_PANEL;                                                        // somewhere in the panel (a gap, the footer)
    if (panel_h < 2) return h;
    for (int s = 0; s < SECTIONS; s++) {
        float y0 = panel_section_top(s);
        if (my < y0) return h;
        if (my < y0 + HEAD_H) {                                                // the header: its two page arrows
            if (panel_page_count(s) > 1) {
                if (mx >= right - 30 && mx < right - 8)       { h.kind = HIT_NEXT; h.section = s; }
                else if (mx >= right - 98 && mx < right - 76) { h.kind = HIT_PREV; h.section = s; }
            }
            return h;
        }
        int r = (int)((my - y0 - HEAD_H) / ROW_H);
        if (r < rows_per_page) {                                               // a file row
            int idx = page[s] * rows_per_page + r;
            if (idx < file_count[s]) { h.kind = HIT_FILE; h.section = s; h.row = idx; }
            return h;
        }
    }
    return h;
}
int panel_section_at(int my) {
    for (int s = 0; s < SECTIONS; s++) {
        float y0 = panel_section_top(s);
        if (my >= y0 && my < y0 + HEAD_H + rows_per_page * ROW_H) return s;
    }
    return -1;
}
float panel_full_h(void)    { return 8 + SECTIONS * (HEAD_H + rows_per_page * ROW_H) + FOOT_H + 6; }
float panel_top(void)       { return TOP + pill_h + 6; }                                   // the panel hangs under the pill
float panel_section_top(int s)    { return panel_top() + 8 + s * (HEAD_H + rows_per_page * ROW_H); }
void panel_fmt_size(wchar_t *out, size_t n, unsigned long long bytes) {
    if (bytes < 1024ull)                 swprintf(out, n, L"%llu B", bytes);
    else if (bytes < 1024ull * 1024)     swprintf(out, n, L"%.1f KB", bytes / 1024.0);
    else if (bytes < 1024ull * 1024 * 1024) swprintf(out, n, L"%.1f MB", bytes / (1024.0 * 1024));
    else                                 swprintf(out, n, L"%.2f GB", bytes / (1024.0 * 1024 * 1024));
}
void panel_fmt_age(wchar_t *out, size_t n, FILETIME when) {
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER a, b;
    a.LowPart = when.dwLowDateTime; a.HighPart = when.dwHighDateTime;
    b.LowPart = now.dwLowDateTime;   b.HighPart = now.dwHighDateTime;
    unsigned long long secs = b.QuadPart > a.QuadPart ? (b.QuadPart - a.QuadPart) / 10000000ull : 0;   // 100-nanosecond ticks
    if (secs < 60)          swprintf(out, n, L"just now");
    else if (secs < 3600)   swprintf(out, n, L"%llum ago", secs / 60);
    else if (secs < 86400)  swprintf(out, n, L"%lluh ago", secs / 3600);
    else if (secs < 604800) swprintf(out, n, L"%llud ago", secs / 86400);
    else {
        SYSTEMTIME st;
        FileTimeToSystemTime(&when, &st);
        swprintf(out, n, L"%02d/%02d/%02d", st.wMonth, st.wDay, st.wYear % 100);
    }
}
int panel_is_selected(int s, int idx) { return idx >= 0 && idx < file_count[s] && sel[s][idx]; }
void panel_select_clear(void) { memset(sel, 0, sizeof sel); sel_count = 0; sel_last_s = sel_last_row = -1; app_content_changed(); }
static void panel_select_set(int s, int idx, int on) {
    if (idx < 0 || idx >= file_count[s] || sel[s][idx] == on) return;
    sel[s][idx] = (unsigned char)on;
    sel_count += on ? 1 : -1;
}
void panel_select_only(int s, int idx) { panel_select_clear(); panel_select_set(s, idx, 1); sel_last_s = s; sel_last_row = idx; app_content_changed(); }
void panel_select_toggle(int s, int idx) {
    if (idx < 0 || idx >= file_count[s]) return;
    panel_select_set(s, idx, !sel[s][idx]);
    sel_last_s = s; sel_last_row = idx;
    app_content_changed();
}
void panel_select_range(int s, int a, int b) {              // every file between two rows of one section
    if (a > b) { int t = a; a = b; b = t; }
    for (int i = a; i <= b; i++) panel_select_set(s, i, 1);
    app_content_changed();
}
void panel_select_page(int s) {                             // everything on the page you are looking at
    for (int r = 0; r < rows_per_page; r++) {
        int idx = page[s] * rows_per_page + r;
        if (idx >= file_count[s]) break;
        panel_select_set(s, idx, 1);
    }
    app_content_changed();
}
static int preview_ends_ci(const wchar_t *name, const wchar_t *ext) {      // does the name end in ".ext" (any letter case)?
    size_t n = wcslen(name), e = wcslen(ext);
    if (n < e + 1 || name[n - e - 1] != L'.') return 0;
    for (size_t i = 0; i < e; i++) {
        wchar_t a = name[n - e + i], b = ext[i];
        if (a >= L'A' && a <= L'Z') a += 32;
        if (b >= L'A' && b <= L'Z') b += 32;
        if (a != b) return 0;
    }
    return 1;
}
int preview_kind_of(const wchar_t *name) {
    static const wchar_t *const images[] = { L"png", L"jpg", L"jpeg", L"gif", L"bmp", L"tif", L"tiff", L"webp", L"ico", NULL };
    static const wchar_t *const videos[] = { L"mp4", L"mkv", L"mov", L"avi", L"wmv", L"webm", L"m4v", L"mpg", L"mpeg", NULL };
    for (int i = 0; images[i]; i++) if (preview_ends_ci(name, images[i])) return PV_IMAGE;
    for (int i = 0; videos[i]; i++) if (preview_ends_ci(name, videos[i])) return PV_VIDEO;
    if (preview_ends_ci(name, L"txt")) return PV_TEXT;
    return PV_NONE;
}
static void preview_clear(Preview *pv) {
    pv->used = 0; pv->kind = PV_NONE; pv->w = pv->h = 0; pv->premul = 0;
    pv->loading = 0; pv->failed = 0;
    pv->text[0] = 0; pv->path[0] = 0; pv->stamp = 0;
}
static Preview *preview_find(const wchar_t *path, FILETIME when) {
    for (int i = 0; i < PREVIEW_CACHE; i++)
        if (previews[i].used && CompareFileTime(&previews[i].when, &when) == 0 && wcscmp(previews[i].path, path) == 0)
            return &previews[i];
    return NULL;
}
static Preview *preview_slot(void) {                            // a free one, or the one we have not used for the longest
    int oldest = -1;
    for (int i = 0; i < PREVIEW_CACHE; i++) {
        if (previews[i].used && &previews[i] == pv_cur) continue;   // never throw away the picture on screen
        if (!previews[i].used) return &previews[i];
        if (oldest < 0 || previews[i].stamp < previews[oldest].stamp) oldest = i;
    }
    return oldest >= 0 ? &previews[oldest] : &previews[0];
}
void preview_place(int mx, int my) {
    int x = mx + PREVIEW_GAP;
    if (x + PREVIEW > W - 2) x = mx - PREVIEW_GAP - PREVIEW;      // no room on the right: flip to the left of the pointer
    if (x < 2) x = 2;
    int y = my - PREVIEW / 2;                                    // centred on the pointer's height...
    if (y < TOP + 2) y = TOP + 2;                                // ...then kept inside the window
    if (y + PREVIEW > H - 2) y = H - 2 - PREVIEW;
    pv_x = x; pv_y = y;
}
static void app_set_goal(void) {
    if (big) { goal_w = msg_w; goal_h = msg_h; }   // open: shows the text
    else     { goal_w = 120;   goal_h = 36; }      // small: just the picture
    if (panel_h > 0.5f) {                          // the box widens and narrows in step with the panel,
        float k = panel_h / panel_full_h();        // so closing is one smooth motion instead of a snap
        if (k > 1) k = 1;
        float wide = 120 + (PANEL_W - 120) * k;
        if (goal_w < wide) goal_w = wide;
    }
}
float panel_shot_x(void) {                      // right of the picture, inside the pill
    float zone = pill_h < 46 ? pill_h : 46;
    return W / 2.0f - pill_w / 2 + zone + 2;
}

static int fails = 0, checks = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); fails++; } } while (0)
#define CHECK_WS(got, want) do { checks++; if (wcscmp((got), (want)) != 0) { printf("FAIL line %d: got '%ls' want '%ls'\n", __LINE__, (got), (want)); fails++; } } while (0)
static FILETIME ft(unsigned long long t) { FILETIME f; f.dwLowDateTime = (unsigned int)(t & 0xffffffffu); f.dwHighDateTime = (unsigned int)(t >> 32); return f; }

int main(void) {
    Hit h; wchar_t b[64];
    for (int i = 0; i < 300; i++) panel_add_entry(0, L"x", (unsigned long long)i, ft(1000 + (unsigned long long)i));
    CHECK(file_count[0] == KEEP);
    for (int i = 0; i + 1 < file_count[0]; i++) CHECK(CompareFileTime(&files[0][i].when, &files[0][i + 1].when) > 0);
    CHECK(files[0][0].size == 299);
    CHECK(files[0][KEEP - 1].size == 300 - KEEP);
    CHECK(panel_page_count(0) == 20);

    file_count[1] = 0;  CHECK(panel_page_count(1) == 0);
    file_count[1] = 13; CHECK(panel_page_count(1) == 1);
    file_count[1] = 14; CHECK(panel_page_count(1) == 2);
    page[1] = 0; panel_turn_page(1, -1); CHECK(page[1] == 0);
    panel_turn_page(1, +1); CHECK(page[1] == 1);
    panel_turn_page(1, +1); CHECK(page[1] == 1);

    pill_w = PANEL_W; pill_h = 36; panel_h = panel_full_h();
    float cx = W / 2.0f, left = cx - pill_w / 2, right = cx + pill_w / 2;
    h = panel_hit_test((int)cx, TOP + 10);                        CHECK(h.kind == HIT_PILL);
    h = panel_hit_test((int)(left - 5), TOP + 10);               CHECK(h.kind == HIT_NONE);
    CHECK(panel_shot_x() > left && panel_shot_x() + SHOT_W < right);
    h = panel_hit_test((int)(panel_shot_x() + SHOT_W / 2), (int)(TOP + pill_h / 2)); CHECK(h.kind == HIT_SHOT);
    h = panel_hit_test((int)(panel_shot_x() + SHOT_W + 4), (int)(TOP + pill_h / 2));     CHECK(h.kind == HIT_PILL);
    h = panel_hit_test((int)cx, (int)(TOP + pill_h + 2));        CHECK(h.kind == HIT_PANEL);
    h = panel_hit_test((int)(left + 20), (int)(panel_section_top(0) + 10));   CHECK(h.kind == HIT_PANEL);
    h = panel_hit_test((int)(right - 20), (int)(panel_section_top(0) + 10));  CHECK(h.kind == HIT_NEXT && h.section == 0);
    h = panel_hit_test((int)(right - 88), (int)(panel_section_top(0) + 10));  CHECK(h.kind == HIT_PREV && h.section == 0);
    h = panel_hit_test((int)(left + 40), (int)(panel_section_top(0) + HEAD_H + 5)); CHECK(h.kind == HIT_FILE && h.section == 0 && h.row == 0);
    page[1] = 0;
    h = panel_hit_test((int)(left + 40), (int)(panel_section_top(1) + HEAD_H + 5)); CHECK(h.kind == HIT_FILE && h.section == 1 && h.row == 0);
    h = panel_hit_test((int)(left + 40), (int)(panel_section_top(1) + HEAD_H + 13 * ROW_H + 5)); CHECK(h.kind == HIT_PANEL);
    h = panel_hit_test((int)cx, (int)(panel_top() + panel_h - 5)); CHECK(h.kind == HIT_PANEL);
    h = panel_hit_test((int)cx, (int)(TOP + pill_h + panel_h + 20)); CHECK(h.kind == HIT_NONE);
    CHECK(panel_section_at((int)(panel_section_top(2) + HEAD_H + 3)) == 2);
    CHECK(panel_section_at((int)(panel_top() + panel_h - 5)) == -1);
    page[0] = 1;
    h = panel_hit_test((int)(left + 40), (int)(panel_section_top(0) + HEAD_H + 5)); CHECK(h.kind == HIT_FILE && h.row == 13);
    page[0] = 0;
    panel_h = 0;
    h = panel_hit_test((int)cx, (int)(TOP + pill_h + 20));        CHECK(h.kind == HIT_NONE);

    panel_fmt_size(b, 64, 0);             CHECK_WS(b, L"0 B");
    panel_fmt_size(b, 64, 1023);          CHECK_WS(b, L"1023 B");
    panel_fmt_size(b, 64, 1024);          CHECK_WS(b, L"1.0 KB");
    panel_fmt_size(b, 64, 1536);          CHECK_WS(b, L"1.5 KB");
    panel_fmt_size(b, 64, 1048576);       CHECK_WS(b, L"1.0 MB");
    panel_fmt_size(b, 64, 1073741824ull); CHECK_WS(b, L"1.00 GB");

    unsigned long long now = 134100000000000000ull;
    fake_now = ft(now);
    panel_fmt_age(b, 64, ft(now - 30ull * 10000000ull));            CHECK_WS(b, L"just now");
    panel_fmt_age(b, 64, ft(now - 300ull * 10000000ull));           CHECK_WS(b, L"5m ago");
    panel_fmt_age(b, 64, ft(now - 7200ull * 10000000ull));          CHECK_WS(b, L"2h ago");
    panel_fmt_age(b, 64, ft(now - 2ull * 86400ull * 10000000ull));  CHECK_WS(b, L"2d ago");
    panel_fmt_age(b, 64, ft(now - 30ull * 86400ull * 10000000ull)); CHECK_WS(b, L"12/21/26");
    panel_fmt_age(b, 64, ft(now + 5000ull));                        CHECK_WS(b, L"just now");

    big = 0; panel_h = 0; app_set_goal(); CHECK(goal_w == 120 && goal_h == 36);
    big = 1; msg_w = 300; msg_h = 46; panel_h = 0; app_set_goal(); CHECK(goal_w == 300 && goal_h == 46);

    // the box widens and narrows in step with the panel, so closing is one smooth motion
    big = 0; panel_h = panel_full_h(); app_set_goal(); CHECK(goal_w == PANEL_W);
    panel_h = panel_full_h() / 2;      app_set_goal(); CHECK(goal_w > 120 && goal_w < PANEL_W);
    panel_h = 0;                       app_set_goal(); CHECK(goal_w == 120);

    // ---------- the preview card ----------
    CHECK(preview_kind_of(L"photo.PNG") == PV_IMAGE);
    CHECK(preview_kind_of(L"a.jpg") == PV_IMAGE);
    CHECK(preview_kind_of(L"clip.mp4") == PV_VIDEO);
    CHECK(preview_kind_of(L"clip.MKV") == PV_VIDEO);
    CHECK(preview_kind_of(L"notes.txt") == PV_TEXT);
    CHECK(preview_kind_of(L"notes.TXT") == PV_TEXT);
    CHECK(preview_kind_of(L"archive.zip") == PV_NONE);
    CHECK(preview_kind_of(L"noext") == PV_NONE);
    CHECK(preview_kind_of(L"txt") == PV_NONE);
    CHECK(preview_kind_of(L"my.txt.bak") == PV_NONE);
    CHECK(preview_kind_of(L"") == PV_NONE);

    H = 1076;
    preview_place(400, 500);
    CHECK(pv_x == 400 + PREVIEW_GAP);
    CHECK(pv_y == 500 - PREVIEW / 2);
    CHECK(pv_x > 400);
    preview_place(W - 10, 500);
    CHECK(pv_x == W - 10 - PREVIEW_GAP - PREVIEW);
    CHECK(pv_x + PREVIEW < W - 10);
    preview_place(400, 20);       CHECK(pv_y == TOP + 2);
    preview_place(400, H - 10);   CHECK(pv_y + PREVIEW <= H - 2);

    for (int i = 0; i < PREVIEW_CACHE; i++) preview_clear(&previews[i]);
    FILETIME t1 = ft(1000), t2 = ft(2000);
    Preview *first = preview_slot();
    first->used = 1; first->kind = PV_IMAGE; first->when = t1; first->stamp = ++preview_clock;
    wcscpy(first->path, L"C:\\x\\a.png");
    CHECK(preview_find(L"C:\\x\\a.png", t1) == first);
    CHECK(preview_find(L"C:\\x\\a.png", t2) == NULL);
    CHECK(preview_find(L"C:\\x\\b.png", t1) == NULL);
    for (int i = 0; i < PREVIEW_CACHE; i++) {
        Preview *s = preview_slot();
        s->used = 1; s->when = t1; s->stamp = ++preview_clock;
        swprintf(s->path, MAX_PATH * 2, L"C:\\x\\f%d.txt", i);
    }
    CHECK(preview_find(L"C:\\x\\a.png", t1) == NULL);
    CHECK(preview_find(L"C:\\x\\f7.txt", t1) != NULL);

    // ---------- the selection ----------
    file_count[0] = 0; page[0] = 0;
    for (int i = 0; i < 40; i++) panel_add_entry(0, L"f", 1, ft(1000 + (unsigned long long)i));
    panel_select_clear();
    CHECK(sel_count == 0);
    panel_select_only(0, 3);    CHECK(sel_count == 1 && panel_is_selected(0, 3));
    panel_select_only(0, 5);    CHECK(sel_count == 1 && !panel_is_selected(0, 3) && panel_is_selected(0, 5));
    panel_select_toggle(0, 5);  CHECK(sel_count == 0 && !panel_is_selected(0, 5));
    panel_select_toggle(0, 7);  CHECK(sel_count == 1 && panel_is_selected(0, 7));
    panel_select_clear(); panel_select_range(0, 2, 5);
    CHECK(sel_count == 4 && panel_is_selected(0, 2) && panel_is_selected(0, 5) && !panel_is_selected(0, 6));
    panel_select_clear(); panel_select_range(0, 5, 2);
    CHECK(sel_count == 4 && panel_is_selected(0, 2) && panel_is_selected(0, 5));
    panel_select_page(0);      CHECK(sel_count == rows_per_page);
    panel_select_clear();
    CHECK(!panel_is_selected(0, 999) && !panel_is_selected(2, 0));
    panel_select_set(0, 999, 1); CHECK(sel_count == 0);

    // =====================================================================
    // THE PREVIEW PIPELINE: the hand-off between the worker and the UI.
    // These are the checks v2.2 did not have - and the one that would have
    // caught the bug that killed the preview card.
    // =====================================================================
    PvState st;
    wchar_t wpath[PV_PATH_MAX];
    unsigned long long gen = 0, gen2 = 0;

    // B1: a finished result is collected exactly once, and asking for the file again
    //     does not throw it away. (This is fault 1, the reason the card never came back.)
    pv_init(&st);
    CHECK(pv_request(&st, L"C:\\x\\a.png") == 1);
    CHECK(pv_take_next(&st, wpath, &gen) == 1);
    CHECK_WS(wpath, L"C:\\x\\a.png");
    CHECK(pv_finish(&st, gen, 1) == 1);
    CHECK(st.ready == 1);
    CHECK(pv_state_of(&st) == PV_READY);
    pv_request(&st, L"C:\\x\\a.png");             // the UI asks again - the result must survive
    CHECK(st.ready == 1);
    CHECK(pv_collect(&st, &gen2) == 1);
    CHECK(gen2 == gen);
    CHECK(st.ready == 0);
    CHECK(pv_collect(&st, &gen2) == 0);              // exactly once

    // B2: asking for the same file twice while it is being read starts ONE job
    pv_init(&st);
    CHECK(pv_request(&st, L"C:\\x\\b.png") == 1);
    CHECK(pv_take_next(&st, wpath, &gen) == 1);
    CHECK(pv_request(&st, L"C:\\x\\b.png") == 0);  // already reading it
    CHECK(pv_request(&st, L"C:\\x\\b.png") == 0);
    CHECK(st.has_next == 0);                          // and nothing extra was queued
    CHECK(pv_take_next(&st, wpath, &gen2) == 0);      // so there is no second job

    // B3: a result for a stale generation is dropped, and the card keeps the current file
    pv_init(&st);
    pv_request(&st, L"C:\\x\\c.png");
    pv_take_next(&st, wpath, &gen);
    pv_request(&st, L"C:\\x\\d.png");               // the mouse moved on: c is cancelled
    CHECK(pv_wants(&st, gen) == 0);
    CHECK(pv_finish(&st, gen, 1) == 0);               // so its result is dropped
    CHECK(st.ready == 0);
    CHECK(pv_take_next(&st, wpath, &gen2) == 1);      // and d is read instead
    CHECK_WS(wpath, L"C:\\x\\d.png");
    CHECK(gen2 != gen);

    // B4: the picture that is on screen is never thrown away by a newer one
    for (int i = 0; i < PREVIEW_CACHE; i++) preview_clear(&previews[i]);
    for (int i = 0; i < PREVIEW_CACHE; i++) {
        previews[i].used = 1;
        previews[i].stamp = (unsigned long long)(PREVIEW_CACHE - i);
        swprintf(previews[i].path, MAX_PATH * 2, L"C:\\x\\s%d.txt", i);
    }
    pv_cur = &previews[0];                            // the oldest one, and the one on screen
    CHECK(preview_slot() != &previews[0]);
    pv_cur = NULL;

    // B5: a cancelled job stops before it writes its result
    pv_init(&st);
    pv_request(&st, L"C:\\x\\e.png");
    pv_take_next(&st, wpath, &gen);
    CHECK(pv_wants(&st, gen) == 1);                   // it is wanted
    pv_request(&st, L"C:\\x\\f.png");               // now it is not
    CHECK(pv_wants(&st, gen) == 0);
    CHECK(pv_finish(&st, gen, 1) == 0);
    CHECK(st.ready == 0);

    // a result that is already waiting is not read a second time
    pv_init(&st);
    pv_request(&st, L"C:\\x\\g.png");
    pv_take_next(&st, wpath, &gen);
    pv_finish(&st, gen, 1);
    CHECK(pv_request(&st, L"C:\\x\\g.png") == 0);
    CHECK(st.has_next == 0);
    CHECK(pv_state_of(&st) == PV_READY);

    // a file that cannot be read leaves nothing waiting, and the job is over
    pv_init(&st);
    pv_request(&st, L"C:\\x\\h.png");
    pv_take_next(&st, wpath, &gen);
    CHECK(pv_finish(&st, gen, 0) == 0);
    CHECK(st.ready == 0);
    CHECK(st.busy == 0);
    CHECK(pv_state_of(&st) == PV_IDLE);


    // =====================================================================
    // THE DRAG: press a file row, move, and the file lifts off.
    // A plain click must stay a click - that is the whole promise of the
    // press-and-move gesture.
    // =====================================================================
    Gesture gg;
    gr_init(&gg);
    CHECK(gg.armed == 0 && gg.dragging == 0);
    gr_press(&gg, 100, 100, 1, 4);
    CHECK(gg.armed == 1 && gg.dragging == 0);
    CHECK(gr_move(&gg, 100, 100) == 0);              // no movement: still a click
    CHECK(gr_move(&gg, 103, 100) == 0);              // 3 px: still a click
    CHECK(gr_move(&gg, 100, 104) == 0);              // 4 px: still a click
    CHECK(gg.dragging == 0);
    CHECK(gr_move(&gg, 105, 100) == 1);              // 5 px: the drag starts
    CHECK(gg.dragging == 1);
    CHECK(gr_move(&gg, 400, 400) == 0);              // and it starts exactly once
    int ps = -1, pr = -1;
    CHECK(gr_payload(&gg, &ps, &pr) == 1);
    CHECK(ps == 1 && pr == 4);                       // the drag carries the one file under the pointer
    gr_release(&gg);
    CHECK(gg.armed == 0 && gg.dragging == 0);
    CHECK(gr_move(&gg, 500, 500) == 0);              // nothing without a press
    CHECK(gr_payload(&gg, &ps, &pr) == 0);

    // the payload is the file under the pointer, never the selection
    gr_init(&gg);
    gr_press(&gg, 10, 10, 2, 7);
    CHECK(gr_payload(&gg, &ps, &pr) == 1);
    CHECK(ps == 2 && pr == 7);

    // a press while a drag is on its way is ignored: there is only ever one drag
    gr_init(&gg);
    gr_press(&gg, 10, 10, 0, 1);
    CHECK(gr_move(&gg, 40, 10) == 1);            // the drag starts
    gr_press(&gg, 90, 90, 1, 9);                 // a press during the drag
    CHECK(gg.dragging == 1);                     // the drag is still the one that is running
    CHECK(gr_move(&gg, 200, 200) == 0);          // and no second one starts
    gr_release(&gg);
    CHECK(gg.dragging == 0);

    // =====================================================================
    // THE ISLAND: it stays, but it goes quiet when you are away.
    // It must never vanish - a program that disappears looks like a
    // program that crashed.
    // =====================================================================
    Island isl;
    isl_init(&isl);
    CHECK(isl.awake == 1 && isl.bright == 1.0f);      // it starts lit: the program is here
    CHECK(isl.leave_at == GR_IDLE);                  // and it does not dim straight away

    CHECK(isl_update(&isl, 1, 0, 0, 0.0f) == 1);     // the pointer is on it
    CHECK(isl.awake == 1 && isl.goal == 1.0f);

    // the pointer leaves: it stays lit for a while, then it dims
    isl_update(&isl, 0, 0, 0, 1.0f);                 // away
    CHECK(isl.awake == 1);                           // still lit
    isl_update(&isl, 0, 0, 0, 2.9f);
    CHECK(isl.awake == 1);                           // 2.9 s: not yet
    isl_update(&isl, 0, 0, 0, 4.0f);
    CHECK(isl.awake == 0);                           // 4 s: it dims
    CHECK(isl.goal == GR_DIM);                       // to a third - not to nothing
    CHECK(isl.goal > 0.2f && isl.goal < 0.5f);

    // a drag, a menu or a message keeps it lit
    CHECK(isl_update(&isl, 0, 0, 1, 5.0f) == 1);
    CHECK(isl.awake == 1 && isl.goal == 1.0f);
    CHECK(isl_update(&isl, 0, 0, 1, 20.0f) == 1);    // even long after the idle time
    CHECK(isl.awake == 1);

    // the hotspot: the top 12 px of the screen, in the middle 560
    CHECK(isl_hot(960, 5, 1920) == 1);
    CHECK(isl_hot(960, 11, 1920) == 1);
    CHECK(isl_hot(960, 12, 1920) == 0);              // below the strip
    CHECK(isl_hot(960, -1, 1920) == 0);              // above the screen
    CHECK(isl_hot(960 - 279, 5, 1920) == 1);         // just inside
    CHECK(isl_hot(960 + 279, 5, 1920) == 1);
    CHECK(isl_hot(960 - 281, 5, 1920) == 0);         // outside the middle
    CHECK(isl_hot(960 + 281, 5, 1920) == 0);
    CHECK(isl_hot(10, 5, 1920) == 0);                // the top left corner: nothing there

    // it wakes up in the hotspot, but only if the pointer rests there
    isl_init(&isl);
    isl_update(&isl, 0, 0, 0, 6.0f);                // dimmed again
    CHECK(isl.awake == 0);
    CHECK(isl_update(&isl, 0, 1, 0, 6.0f) == 0);     // the pointer just arrived at the top
    CHECK(isl.awake == 0);
    CHECK(isl_update(&isl, 0, 1, 0, 6.05f) == 0);    // too soon
    CHECK(isl_update(&isl, 0, 1, 0, 6.20f) == 1);    // now it is awake
    CHECK(isl.awake == 1);
    CHECK(isl_update(&isl, 0, 1, 0, 9.0f) == 1);     // and it stays awake there

    // the brightness eases between full and dim
    isl_init(&isl);
    isl_update(&isl, 0, 0, 0, 10.0f);               // away for a long time: dim
    CHECK(isl.awake == 0);
    isl_tick(&isl, 0.05f);
    CHECK(isl.bright < 1.0f && isl.bright > GR_DIM); // on its way down
    for (int i = 0; i < 20; i++) isl_tick(&isl, 0.05f);
    CHECK(isl.bright == GR_DIM);                    // all the way down
    isl_update(&isl, 1, 0, 0, 11.0f);               // the pointer comes back
    isl_tick(&isl, 0.05f);
    CHECK(isl.bright > GR_DIM && isl.bright < 1.0f); // on its way up
    for (int i = 0; i < 20; i++) isl_tick(&isl, 0.05f);
    CHECK(isl.bright == 1.0f);                      // and all the way up

    if (fails) printf("%d of %d checks FAILED\n", fails, checks);
    else       printf("all %d checks passed\n", checks);
    return fails != 0;
}
