import re, os

ISL = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))   # island/
SRC = {f: open(os.path.join(ISL, f), encoding='utf-8').read().split('\n')
       for f in ['island.c', 'panel.c', 'preview.c']}

# The island's window has to be shown somewhere, or the program runs and draws
# every frame into a window nobody can ever see. (That happened in v2.5.)
def _shows_window(lines):
    for l in lines:
        t = l.strip()
        if t.startswith('//') or t.startswith('*'): continue      # a comment is not a call
        if t.startswith('ShowWindow(win, SW_SHOWNOACTIVATE)'): return True
    return False
if not _shows_window(SRC['island.c']):
    raise SystemExit('FAIL: island.c never calls ShowWindow(win, SW_SHOWNOACTIVATE) '
                     '- the island would run but never be seen')

# ---------------------------------------------------------------------------
# the v3 rules. Each one is a promise about how the island behaves, and each
# one is checked here, against the REAL source files. If a rule is quietly
# undone later, the tests refuse to build.
# ---------------------------------------------------------------------------
def _src(name):
    return open(os.path.join(ISL, name), encoding='utf-8').read()

def _need(name, needle, why):
    if needle not in _src(name):
        raise SystemExit('FAIL: %s no longer contains %r - %s' % (name, needle, why))

def _must_not(name, needle, why):
    if needle in _src(name):
        raise SystemExit('FAIL: %s contains %r - %s' % (name, needle, why))

# the clock is REAL: no fake 16 ms a tick
_must_not('island.c', 'clock_t_ += 0.016f',
          'the island is back on a fake clock, so it runs in slow motion')
_need('island.c', 'QueryPerformanceCounter',
      'the island has no real clock, so the motion depends on how fast the ticks come')

# the pulse has its own clock and stops when the island dims
_must_not('draw.c', 'sinf(clock_t_ * 3.0f)',
          'the pulse is back on the main clock, so the island can never sit still')
_need('draw.c', 'pulse_t_',
      'the pulse has no clock of its own, so the island never stops animating')

# only the part of the window that changed is handed to Windows
_must_not('draw.c', 'SIZE size = { W, H };',
          'the whole 1080x1056 window is uploaded every frame again')
_need('island.c', 'app_msg_point();',
      'clicks are read in window pixels again, so they land on the wrong file (the v3.0 bug)')
_must_not('island.c', 'wheel_hook = SetWindowsHookEx',
          'the mouse hook is back on the drawing thread, so the mouse of the whole PC waits for the island')
_need('island.c', 'hook_thread',
      'the mouse hook has no thread of its own')
_need('island.c', 'int drew = draw_needed();',
      'the island draws frames that look exactly like the last one again')
_need('draw.c', '&dst, &size, canvas, &from',
      'the upload is not limited to the part that changed')

# the island goes to sleep instead of drawing a picture that never changes
_need('island.c', 'if (app_asleep) WaitMessage();',
      'the island never sleeps, so it wakes up 60 times a second for nothing')
_need('island.c', 'pace_wait(app_tick());',
      'the frames no longer follow the screen, so the animation stutters')
_need('oledrag.c', 'SHDoDragDrop(',
      'the drag is hand-made again - the last one could never drop')
_need('island.c', 'content_rev',
      'the island cannot tell whether anything visible changed')

def code_of(l):
    out, i, in_s = [], 0, False
    while i < len(l):
        ch = l[i]
        if in_s:
            out.append(ch)
            if ch == '\\' and i + 1 < len(l):
                out.append(l[i+1]); i += 1
            elif ch == '"': in_s = False
            i += 1; continue
        if ch == '"':
            in_s = True; out.append(ch); i += 1; continue
        if ch == '/' and i + 1 < len(l) and l[i+1] == '/': break
        out.append(ch); i += 1
    return ''.join(out).rstrip()

def grab(name):
    for f, lines in SRC.items():
        for i, l in enumerate(lines):
            if not l or l[0] in ' \t#/': continue
            if not re.search(r'\b%s\s*\(' % re.escape(name), l): continue
            c = code_of(l)
            if c.endswith(';'): continue
            if c.endswith('}'): return l
            out = [l]
            for j in range(i + 1, len(lines)):
                out.append(lines[j])
                if lines[j] == '}':
                    break
            return '\n'.join(out)
    raise SystemExit('not found: ' + name)

def grab_define(name):
    for f, lines in SRC.items():
        for l in lines:
            if l.startswith('#define %s ' % name) or l.startswith('#define %s(' % name):
                return l
    h = open(os.path.join(ISL, 'island.h'), encoding='utf-8').read().split('\n')
    for l in h:
        if l.startswith('#define %s ' % name) or l.startswith('#define %s(' % name):
            return l
    raise SystemExit('define not found: ' + name)

def grab_line(prefix):
    for f, lines in SRC.items():
        for l in lines:
            if l.startswith(prefix):
                return l
    h = open(os.path.join(ISL, 'island.h'), encoding='utf-8').read().split('\n')
    for l in h:
        if l.startswith(prefix):
            return l
    raise SystemExit('line not found: ' + prefix)

def grab_typedef(marker, end_prefix):
    pools = list(SRC.values()) + [open(os.path.join(ISL, 'island.h'), encoding='utf-8').read().split('\n')]
    for lines in pools:
        for i, l in enumerate(lines):
            if not l.startswith('typedef struct {'):
                continue
            if marker not in l and not (i + 1 < len(lines) and marker in lines[i + 1]):
                continue
            if l.rstrip().endswith(';'):
                return l
            out = [l]
            for j in range(i + 1, len(lines)):
                out.append(lines[j])
                if lines[j].startswith(end_prefix):
                    return '\n'.join(out)
    h = open(os.path.join(ISL, 'island.h'), encoding='utf-8').read().split('\n')
    for i, l in enumerate(h):
        if l.startswith('typedef struct {') and i + 1 < len(h) and marker in h[i + 1]:
            out = [l]
            for j in range(i + 1, len(h)):
                out.append(h[j])
                if h[j].startswith(end_prefix):
                    return '\n'.join(out)
    raise SystemExit('typedef not found')

header = '''// the island's logic, compiled on Linux and run against the real source files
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
'''

for d in ['W', 'TOP', 'ISLAND_VERSION', 'SECTIONS', 'PER_PAGE', 'KEEP', 'PANEL_W', 'ROW_H', 'HEAD_H',
          'FOOT_H', 'PREVIEW', 'PREVIEW_PAD', 'PREVIEW_CACHE', 'PREVIEW_GAP', 'PREVIEW_TEXT_CHARS',
          'SHOT_W', 'SHOT_H']:
    header += grab_define(d) + '\n'
header += grab_line('enum { HIT_NONE') + '\n'
header += grab_line('enum { PV_NONE') + '\n'
header += grab_typedef('int used;', '} Preview;') + '\n'
header += grab_typedef('wchar_t name[MAX_PATH];', '} Entry;') + '\n'
header += grab_line('typedef struct { int kind, section, row; } Hit;') + '\n'
header += '''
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
'''

funcs = ['panel_add_entry', 'panel_page_count', 'panel_turn_page', 'panel_hit_test',
         'panel_section_at', 'panel_full_h', 'panel_top', 'panel_section_top',
         'panel_fmt_size', 'panel_fmt_age', 'panel_is_selected', 'panel_select_clear',
         'panel_select_set', 'panel_select_only', 'panel_select_toggle', 'panel_select_range',
         'panel_select_page', 'preview_ends_ci', 'preview_kind_of', 'preview_clear',
         'preview_find', 'preview_slot', 'preview_place', 'app_set_goal', 'panel_shot_x']
protos = []
for f in funcs:
    first = code_of(grab(f).split('\n')[0])
    protos.append(first[:first.index('{')].strip() + ';')
body = '\n'.join(protos) + '\n\n' + '\n'.join(grab(f) for f in funcs)

tail = '''
static int fails = 0, checks = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { printf("FAIL line %d: %s\\n", __LINE__, #cond); fails++; } } while (0)
#define CHECK_WS(got, want) do { checks++; if (wcscmp((got), (want)) != 0) { printf("FAIL line %d: got '%ls' want '%ls'\\n", __LINE__, (got), (want)); fails++; } } while (0)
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
    wcscpy(first->path, L"C:\\\\x\\\\a.png");
    CHECK(preview_find(L"C:\\\\x\\\\a.png", t1) == first);
    CHECK(preview_find(L"C:\\\\x\\\\a.png", t2) == NULL);
    CHECK(preview_find(L"C:\\\\x\\\\b.png", t1) == NULL);
    for (int i = 0; i < PREVIEW_CACHE; i++) {
        Preview *s = preview_slot();
        s->used = 1; s->when = t1; s->stamp = ++preview_clock;
        swprintf(s->path, MAX_PATH * 2, L"C:\\\\x\\\\f%d.txt", i);
    }
    CHECK(preview_find(L"C:\\\\x\\\\a.png", t1) == NULL);
    CHECK(preview_find(L"C:\\\\x\\\\f7.txt", t1) != NULL);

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
    CHECK(pv_request(&st, L"C:\\\\x\\\\a.png") == 1);
    CHECK(pv_take_next(&st, wpath, &gen) == 1);
    CHECK_WS(wpath, L"C:\\\\x\\\\a.png");
    CHECK(pv_finish(&st, gen, 1) == 1);
    CHECK(st.ready == 1);
    CHECK(pv_state_of(&st) == PV_READY);
    pv_request(&st, L"C:\\\\x\\\\a.png");             // the UI asks again - the result must survive
    CHECK(st.ready == 1);
    CHECK(pv_collect(&st, &gen2) == 1);
    CHECK(gen2 == gen);
    CHECK(st.ready == 0);
    CHECK(pv_collect(&st, &gen2) == 0);              // exactly once

    // B2: asking for the same file twice while it is being read starts ONE job
    pv_init(&st);
    CHECK(pv_request(&st, L"C:\\\\x\\\\b.png") == 1);
    CHECK(pv_take_next(&st, wpath, &gen) == 1);
    CHECK(pv_request(&st, L"C:\\\\x\\\\b.png") == 0);  // already reading it
    CHECK(pv_request(&st, L"C:\\\\x\\\\b.png") == 0);
    CHECK(st.has_next == 0);                          // and nothing extra was queued
    CHECK(pv_take_next(&st, wpath, &gen2) == 0);      // so there is no second job

    // B3: a result for a stale generation is dropped, and the card keeps the current file
    pv_init(&st);
    pv_request(&st, L"C:\\\\x\\\\c.png");
    pv_take_next(&st, wpath, &gen);
    pv_request(&st, L"C:\\\\x\\\\d.png");               // the mouse moved on: c is cancelled
    CHECK(pv_wants(&st, gen) == 0);
    CHECK(pv_finish(&st, gen, 1) == 0);               // so its result is dropped
    CHECK(st.ready == 0);
    CHECK(pv_take_next(&st, wpath, &gen2) == 1);      // and d is read instead
    CHECK_WS(wpath, L"C:\\\\x\\\\d.png");
    CHECK(gen2 != gen);

    // B4: the picture that is on screen is never thrown away by a newer one
    for (int i = 0; i < PREVIEW_CACHE; i++) preview_clear(&previews[i]);
    for (int i = 0; i < PREVIEW_CACHE; i++) {
        previews[i].used = 1;
        previews[i].stamp = (unsigned long long)(PREVIEW_CACHE - i);
        swprintf(previews[i].path, MAX_PATH * 2, L"C:\\\\x\\\\s%d.txt", i);
    }
    pv_cur = &previews[0];                            // the oldest one, and the one on screen
    CHECK(preview_slot() != &previews[0]);
    pv_cur = NULL;

    // B5: a cancelled job stops before it writes its result
    pv_init(&st);
    pv_request(&st, L"C:\\\\x\\\\e.png");
    pv_take_next(&st, wpath, &gen);
    CHECK(pv_wants(&st, gen) == 1);                   // it is wanted
    pv_request(&st, L"C:\\\\x\\\\f.png");               // now it is not
    CHECK(pv_wants(&st, gen) == 0);
    CHECK(pv_finish(&st, gen, 1) == 0);
    CHECK(st.ready == 0);

    // a result that is already waiting is not read a second time
    pv_init(&st);
    pv_request(&st, L"C:\\\\x\\\\g.png");
    pv_take_next(&st, wpath, &gen);
    pv_finish(&st, gen, 1);
    CHECK(pv_request(&st, L"C:\\\\x\\\\g.png") == 0);
    CHECK(st.has_next == 0);
    CHECK(pv_state_of(&st) == PV_READY);

    // a file that cannot be read leaves nothing waiting, and the job is over
    pv_init(&st);
    pv_request(&st, L"C:\\\\x\\\\h.png");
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

    if (fails) printf("%d of %d checks FAILED\\n", fails, checks);
    else       printf("all %d checks passed\\n", checks);
    return fails != 0;
}
'''

open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'test.c'), 'w', encoding='utf-8').write(header + body + '\n' + tail)
print('test.c rebuilt from the split sources')
