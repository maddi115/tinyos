// island - a floating black pill at the top of your screen.
// It starts small (just your picture), grows to show whatever maddis-os sends it,
// then shrinks back by itself after a few seconds (click it to see the last message again).
// A message can have several lines (maddis-os puts a 0x1F between them): those are shown
// in a typewriter font, so ASCII art like the maddis-os logo looks right.
// Point at the pill and it opens a panel with your newest files from Downloads,
// Screenshots and your home folder: click one to open it, or drop files on a section
// to copy them into that folder. Rest on a file and a 300 x 300 card shows a preview
// (pictures, videos, .txt files). The look follows shadcn/ui's dark theme.
// No window frame, no taskbar button. Always on top.
//
//   left-click   = show the last message again / shrink      (on a file: open it)
//   mouse wheel  = older / newer page of files
//   rest on a file = a 300 x 300 preview card (picture, video frame, or the start of a .txt)
//   right-click  = close
//   Esc          = close
//
// The dot:  green = connected to maddis-os,  grey = waiting for maddis-os.
// Your own picture: put a file called dot.png next to island.exe and it replaces the dot,
//                   cut into a circle (full color = connected, faded = waiting).
// maddis-os talks to us through its second serial port (COM2), which QEMU puts on localhost:4444.
// In maddis-os, type:  notify hello there
//
// Build (in Ubuntu):  make island      (six files, one command)

#include "island.h"
#include <stdio.h>
#include <psapi.h>                 // how much memory we use (the function itself is in kernel32)


HWND win;
HDC canvas;
unsigned *px;             // the pixels we draw_frame: 0xAARRGGBB
HFONT font, mono, font_row, font_head, font_foot;   // message, ASCII art, file rows, headers, footer
HFONT font_pv, font_badge;                          // the preview's text, the count badges
int H = 180;              // canvas height: grows to fit the panel (worked out at startup)
int win_x, win_y;                 // where the window sits on the screen
int screen_w, screen_h;          // the screen's size in pixels
int rows_per_page = PER_PAGE;   // fewer on a short screen, so the home folder is never cut off

// the pill's size right now, where it wants to be, and how fast it's moving
float pill_w = 36, pill_h = 36, goal_w, goal_h, speed_w = 0, speed_h = 0;
float text_fade = 0, clock_t_ = 0, msg_w = 290, msg_h = 46, close_at = 0;

// ---------- v3: the real clock ----------
// The island used to add a FAKE 16 ms to its clock on every tick. A tick that
// actually took 40 ms still moved the clock by 16 ms, so every animation ran
// in slow motion and the mouse felt laggy. Now the clock is real: everything
// is driven by the time that actually passed, so the motion is the same at
// 30, 60 or 144 Hz.
float pulse_t_ = 0;            // the pulse's own clock - it stops when the island dims
int frame_count = 0;
float frame_ms = 0, upload_ms = 0;
unsigned content_rev = 0;
static double tick_last_ms = 0;

// GetTickCount64 only moves every ~16 ms, which is a whole frame. This one is exact.
double app_now_ms(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)f.QuadPart;
}

// Every time something VISIBLE changes, this goes up. The idle detector
// compares it with the revision of the last frame we drew: if they match,
// the frame would look exactly the same, so we do not draw it at all.
void app_content_changed(void) { content_rev++; }
static int big = 0;                       // start small: nothing to show yet
static wchar_t message[MAX_MSG + 1] = L"";
wchar_t *lines[MAX_LINES];         // the message split into lines
int line_count = 0, line_h = 16;

// the panel: how tall it is now, where it wants to be, and how fast it's moving
float panel_h = 0, panel_goal = 0, panel_speed = 0, panel_fade = 0;
static int panel_open = 0;
static float leave_at = 0, scan_at = 0;
int mouse_x = -1, mouse_y = -1;    // the mouse in window pixels (-1 = not over the island)
Entry files[SECTIONS][KEEP];
int file_count[SECTIONS], page[SECTIONS], folder_ok[SECTIONS];
wchar_t folder[SECTIONS][MAX_PATH];
const wchar_t *const section_name[SECTIONS] = { L"Downloads", L"Screenshots", L"Home" };
wchar_t status[128] = L"";         // what the footer says for a few seconds after you drop files
float status_until = 0;

// ---------- what you have selected ----------
unsigned char sel[SECTIONS][KEEP];  // 1 = this file is picked
int sel_count = 0;
int sel_last_s = -1, sel_last_row = -1;   // the last row you clicked (Shift+click counts from here)

// ---------- the island's own life, and the drag ----------
Island island;                       // lit, or dimmed because you are away
float island_bright = 1.0f;          // what the drawer paints with
int drag_active = 0;                 // a file is on its way out of the island
wchar_t drag_name[128];              // what is being dragged
static Gesture gesture;              // press a row and move = a drag
static wchar_t press_path[MAX_PATH * 2 + 2];   // the file the press happened on, kept as it was

// ---------- the app_cable to maddis-os ----------
static SOCKET sock = INVALID_SOCKET;
int connected = 0, connecting = 0, wait_ticks = 0;
static char inbuf[1024];
static int inlen = 0;

float app_clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

// ---------- v3: the debug HUD (F3) ----------
// It shows what the island is actually doing: how fast it is running, how
// long our own drawing takes, and how much we hand over to Windows. While it
// is on, the same numbers go to C:\\maddis\\island-frames.txt once a second.
// (Only while it is on: writing a file every second for ever is not idle.)
int hud_on = 0;
int hud_fps = 0, hud_fps_count = 0;
float hud_fps_time = 0;
int upload_kb = 0, skipped_frames = 0;

static void hud_write_file(void) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);
    wchar_t *slash = wcsrchr(path, L'\\');
    if (slash) wcscpy(slash + 1, L"island-frames.txt");
    FILE *f = NULL;
    if (_wfopen_s(&f, path, L"w") != 0 || !f) return;
    fwprintf(f, L"frames=%d fps=%d draw_ms=%.2f upload_ms=%.2f upload_kb=%d skipped=%d clock=%.2f\n",
             frame_count, hud_fps, frame_ms, upload_ms, upload_kb, skipped_frames, clock_t_);
    fclose(f);
}

static void hud_tick(float dt) {
    static int last_count = 0;
    hud_fps_count += frame_count - last_count;          // frames really drawn, not timer ticks
    last_count = frame_count;
    hud_fps_time += dt;
    if (hud_fps_time >= 1.0f) {
        hud_fps = (int)(hud_fps_count / hud_fps_time + 0.5f);
        hud_fps_count = 0;
        hud_fps_time = 0;
        if (hud_on) { hud_write_file(); app_content_changed(); }
    }
}

// ---------- Inter: if the font files are next to island.exe, use them ----------
static int have_inter = 0;
static void app_load_fonts(void) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);                // where island.exe lives
    wchar_t *slash = wcsrchr(path, L'\\');
    if (!slash) return;
    static const wchar_t *const files[] = { L"Inter-Regular.ttf", L"Inter-Medium.ttf", L"Inter-SemiBold.ttf", NULL };
    for (int i = 0; files[i]; i++) {
        wcscpy(slash + 1, files[i]);
        if (AddFontResourceExW(path, FR_PRIVATE, 0)) have_inter = 1;   // private: only this program sees it
    }
}
float icon[ICON * ICON][4];          // premultiplied: alpha, red, green, blue (0..1)
int have_icon = 0;

static void app_load_icon(void) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);                // where island.exe lives
    wchar_t *slash = wcsrchr(path, L'\\');
    if (!slash) return;
    wcscpy(slash + 1, L"dot.png");

    GdiplusStartupInput in = { 1, NULL, FALSE, FALSE };
    ULONG_PTR token;
    if (GdiplusStartup(&token, &in, NULL) != Ok) return;
    GpBitmap *img = NULL;
    if (GdipCreateBitmapFromFile(path, &img) != Ok || !img) return;   // no dot.png: keep the plain dot
    UINT w = 0, h = 0;
    GdipGetImageWidth((GpImage *)img, &w);
    GdipGetImageHeight((GpImage *)img, &h);
    GpRect all = { 0, 0, (INT)w, (INT)h };
    BitmapData bits;
    if (w == 0 || h == 0 || GdipBitmapLockBits(img, &all, ImageLockModeRead, PixelFormat32bppARGB, &bits) != Ok) {
        GdipDisposeImage((GpImage *)img); return;
    }
    // fill the square with the middle of the picture (like a profile pic), averaging the pixels in each spot
    float scale = (float)(w < h ? w : h) / ICON;
    float off_x = (ICON - w / scale) / 2, off_y = (ICON - h / scale) / 2;
    for (int oy = 0; oy < ICON; oy++) for (int ox = 0; ox < ICON; ox++) {
        float sx0 = (ox - off_x) * scale, sy0 = (oy - off_y) * scale;
        float sum[4] = { 0, 0, 0, 0 }; int n = 0;
        for (float sy = sy0; sy < sy0 + scale; sy += scale > 1 ? 1 : scale)
            for (float sx = sx0; sx < sx0 + scale; sx += scale > 1 ? 1 : scale) {
                n++;
                if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;          // outside the picture: see-through
                unsigned c = ((unsigned *)((char *)bits.Scan0 + (int)sy * bits.Stride))[(int)sx];
                float a = (c >> 24) / 255.0f;
                sum[0] += a;
                sum[1] += a * ((c >> 16) & 255) / 255.0f;
                sum[2] += a * ((c >> 8) & 255) / 255.0f;
                sum[3] += a * (c & 255) / 255.0f;
            }
        for (int k = 0; k < 4; k++) icon[oy * ICON + ox][k] = n ? sum[k] / n : 0;
    }
    GdipBitmapUnlockBits(img, &bits);
    GdipDisposeImage((GpImage *)img);
    have_icon = 1;
    app_content_changed();                       // the picture changed
}

// read the picture at any position (smoothly blending the 4 nearest pixels)
void app_icon_at(float u, float v, float out[4]) {
    u = app_clampf(u, 0, ICON - 1.001f); v = app_clampf(v, 0, ICON - 1.001f);
    int x = (int)u, y = (int)v; float fx = u - x, fy = v - y;
    for (int k = 0; k < 4; k++)
        out[k] = icon[y * ICON + x][k] * (1 - fx) * (1 - fy) + icon[y * ICON + x + 1][k] * fx * (1 - fy)
               + icon[(y + 1) * ICON + x][k] * (1 - fx) * fy + icon[(y + 1) * ICON + x + 1][k] * fx * fy;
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

static void app_open_for_a_while(void) { big = 1; close_at = clock_t_ + SHOW_SECONDS; app_set_goal(); }

// show a new message: split it into lines, measure it, then make the pill pop to fit it
static void app_show_message(const char *text) {
    int n = MultiByteToWideChar(CP_UTF8, 0, text, -1, message, MAX_MSG);
    if (n <= 0) return;
    app_content_changed();                      // the words on the island changed
    message[MAX_MSG] = 0;
    line_count = 0;
    wchar_t *p = message;
    while (line_count < MAX_LINES) {
        lines[line_count++] = p;
        wchar_t *sep = wcschr(p, 0x1F);
        if (!sep) break;
        *sep = 0;
        p = sep + 1;
    }
    float widest = 0;
    SelectObject(canvas, line_count > 1 ? mono : font);
    for (int i = 0; i < line_count; i++) {
        SIZE sz;
        GetTextExtentPoint32W(canvas, lines[i], (int)wcslen(lines[i]), &sz);
        if (sz.cx > widest) widest = (float)sz.cx;
        line_h = sz.cy;
    }
    if (line_count > 1) { msg_w = app_clampf(widest + 46 + 30 + SHOT_W + 8, 160, MSG_MAX_W); msg_h = app_clampf(line_count * line_h + 26.0f, 46, MSG_MAX_H); }
    else                { msg_w = app_clampf(widest + 90 + SHOT_W + 8, 160, MSG_MAX_W);      msg_h = 46; }
    app_open_for_a_while();
    speed_h += 420;                               // a little "pop" so you notice it
    text_fade = 0;
}

static void app_disconnect(void) {
    if (sock != INVALID_SOCKET) closesocket(sock);
    sock = INVALID_SOCKET;
    if (connected) app_content_changed();       // the dot changes colour
    connected = connecting = 0;
    wait_ticks = 60;                             // try again in about a second
    inlen = 0;
}

// called every frame: connect if we can, read any new lines
static void app_cable(int ticks) {            // ticks = how many 1/60 s went by (the timer is slower while asleep)
    if (sock == INVALID_SOCKET) {
        if (wait_ticks > 0) { wait_ticks -= ticks; return; }
        sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) { wait_ticks = 60; return; }
        u_long nb = 1;
        ioctlsocket(sock, FIONBIO, &nb);         // don't freeze the animation while connecting
        struct sockaddr_in a = { 0 };
        a.sin_family = AF_INET;
        a.sin_port = htons(PORT);
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        connect(sock, (struct sockaddr *)&a, sizeof a);
        connecting = 1;
        wait_ticks = 180;                        // give it about 3 seconds
        return;
    }
    if (connecting) {
        fd_set wr, ex; FD_ZERO(&wr); FD_ZERO(&ex); FD_SET(sock, &wr); FD_SET(sock, &ex);
        struct timeval now = { 0, 0 };
        if (select(0, NULL, &wr, &ex, &now) > 0) {
            if (FD_ISSET(sock, &ex)) { app_disconnect(); return; }
            connecting = 0; connected = 1;
            app_content_changed();               // the dot turns green
        } else if ((wait_ticks -= ticks) <= 0) app_disconnect();
        return;
    }
    for (;;) {                                   // read whatever maddis-os sent
        int n = recv(sock, inbuf + inlen, (int)sizeof inbuf - 1 - inlen, 0);
        if (n == 0) { app_disconnect(); return; }    // maddis-os turned off
        if (n < 0) { if (WSAGetLastError() != WSAEWOULDBLOCK) app_disconnect(); return; }
        inlen += n;
        inbuf[inlen] = 0;
        char *nl;
        while ((nl = memchr(inbuf, '\n', inlen)) != NULL) {   // one line = one message
            *nl = 0;
            if (nl > inbuf && nl[-1] == '\r') nl[-1] = 0;
            if (inbuf[0]) app_show_message(inbuf);
            int used = (int)(nl - inbuf) + 1;
            memmove(inbuf, nl + 1, inlen - used);
            inlen -= used;
        }
        if (inlen >= (int)sizeof inbuf - 1) inlen = 0;          // a line that never ends: drop it
    }
}

// ---------- v3: the springs and the fades follow the REAL time ----------
// Every one of these used to move a fixed step on every tick, so the motion
// depended on how fast the ticks came: the same island looked different at
// 30 Hz and at 144 Hz. Now each step is scaled by how long the tick really
// took, so the motion is the same everywhere. At 60 Hz every number below is
// exactly what it was before.

// a fade that moves 'rate' of the way per 1/60 s, whatever the real dt is
static float app_fade(float cur, float want, float rate, float dt) {
    cur += (want - cur) * (1.0f - (float)pow(1.0 - rate, dt * 60.0f));
    return fabsf(want - cur) < 0.004f ? want : cur;      // arrived: really stop, so the island can rest
}

// Move toward the goal like a spring. This is the exact answer for a spring, not a step-by-step
// guess, so the motion is the same curve at any frame rate.
//   quick  = how fast it gets there      bounce = 1 none, 0.8 a touch
// Speeds are in pixels per second.
#define SPRING_QUICK 19.0f
#define SPRING_BOUNCE 0.80f
#define NOTIFY_TAG 0x4D444F53             // "MDOS": this message is for the island
#define WM_ISLAND_DRAG  (WM_APP + 4)      // the tick -> the window: start carrying the file
static void app_spring(float *now, float *speed, float goal, float quick, float bounce, float dt) {
    float x = *now - goal, v = *speed, e;
    if (bounce >= 1.0f) {
        e = expf(-quick * dt);
        float k = v + quick * x;
        *now = goal + (x + k * dt) * e;
        *speed = (v - quick * k * dt) * e;
    } else {
        float w = quick * sqrtf(1.0f - bounce * bounce), a = bounce * quick;
        float k = (v + a * x) / w, c = cosf(w * dt), n = sinf(w * dt);
        e = expf(-a * dt);
        *now = goal + e * (x * c + k * n);
        *speed = e * (v * c - (a * k + w * x) * n);
    }
    if (fabsf(goal - *now) < 0.1f && fabsf(*speed) < 4.0f) { *now = goal; *speed = 0; }   // arrived: really stop
}

// =====================================================================
// YOUR FILES: Downloads, Screenshots, and your home folder
// =====================================================================

// The three folders we ask Windows for. These IDs are fixed numbers (they are FOLDERID_Downloads,
// FOLDERID_Screenshots and FOLDERID_Profile), written out here so the program needs no library for them.
static const KNOWNFOLDERID id_downloads   = { 0x374de290, 0x123f, 0x4565, { 0x91, 0x64, 0x39, 0xc4, 0x92, 0x5e, 0x46, 0x7b } };
static const KNOWNFOLDERID id_screenshots = { 0xb7bede81, 0xdf94, 0x4682, { 0xa7, 0xd8, 0x57, 0xa5, 0x26, 0x20, 0xb8, 0x6f } };
static const KNOWNFOLDERID id_profile     = { 0x5e6c858f, 0x0e22, 0x4760, { 0x9a, 0xfe, 0xea, 0x33, 0x17, 0xb6, 0x71, 0x73 } };

void app_status(const wchar_t *text) {
    wcsncpy(status, text, 127);
    status[127] = 0;
    status_until = clock_t_ + 4.0f;
}

int menu_open = 0, menu_x = 0, menu_y = 0, menu_hover = -1, menu_paste_ok = 1;

int pv_x = 0, pv_y = 0;                  // where the card sits this frame
float preview_fade = 0;                  // 0 = hidden, 1 = fully there
static int pv_section = -1, pv_row = -1;        // the file the mouse is resting on
static float pv_since = 0;                      // since when
static int pv_loaded = 0;                       // have we tried to read it yet?
Preview *pv_cur = NULL;                  // the preview being shown

// v3: the timer runs at 16 ms while the island is doing something, and at
// 120 ms while it is asleep. The island still wakes up when you reach for it
// (120 ms is far below what an eye notices), but it stops waking up 60 times
// a second to draw a picture that never changes.
#define TIMER_DRAG 10                    // while Windows runs a drag it only gives us our timer
#define TIMER_SLOW 120
static int app_asleep = 0;               // dimmed and still: the main loop just waits
static void hook_publish(int on);

// ---------- v3.2: one frame per screen refresh ----------
// A Windows timer ticks unevenly (15 ms, then 31 ms...), and the eye sees that as stutter.
// So while something moves we wait for the screen itself. On a 120 or 144 Hz screen every
// second refresh is used: an even 60-72 frames a second.
static HRESULT (WINAPI *dwm_flush)(void) = NULL;
static HANDLE pace_timer = NULL;
static double pace_last = 0;

static void pace_init(void) {
    HMODULE m = LoadLibraryW(L"dwmapi.dll");
    if (m) dwm_flush = (HRESULT (WINAPI *)(void))(void *)GetProcAddress(m, "DwmFlush");
    pace_timer = CreateWaitableTimerExW(NULL, NULL, 2 /* high resolution, Windows 10 1803+ */, TIMER_ALL_ACCESS);
    if (!pace_timer) pace_timer = CreateWaitableTimerW(NULL, FALSE, NULL);
}
static void pace_sleep(double ms) {
    if (ms <= 0.2) return;
    LARGE_INTEGER t;
    t.QuadPart = -(LONGLONG)(ms * 10000.0);
    if (pace_timer && SetWaitableTimer(pace_timer, &t, 0, NULL, NULL, FALSE)) WaitForSingleObject(pace_timer, 100);
    else Sleep((DWORD)ms);
}
static void pace_wait(int moving) {
    for (int i = 0; moving && dwm_flush && i < 4; i++) {
        double t = app_now_ms();
        if (dwm_flush() != S_OK || app_now_ms() - t < 0.5) break;       // it did not wait: use the clock
        if (app_now_ms() - pace_last > 12.0) { pace_last = app_now_ms(); return; }
    }
    double due = pace_last + 1000.0 / 60.0, now = app_now_ms();
    pace_sleep(due - now);
    now = app_now_ms();
    pace_last = now - due > 8.0 ? now : due;                            // keep the beat, unless we fell behind
}

// ---------- v3.2: what the island and the PC are using ----------
wchar_t stats_text[96] = L"";
int stats_rev = 0;
static unsigned long long ft64(FILETIME f) { return ((unsigned long long)f.dwHighDateTime << 32) | f.dwLowDateTime; }
static void stats_update(void) {
    static unsigned long long own_was, busy_was, all_was;
    FILETIME a, b, k, u, idle, sk, su;
    if (!GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u) || !GetSystemTimes(&idle, &sk, &su)) return;
    unsigned long long own = ft64(k) + ft64(u), all = ft64(sk) + ft64(su), busy = all - ft64(idle);   // (kernel time includes idle)
    double d = (double)(all - all_was);
    double own_pct = d > 0 ? 100.0 * (double)(own - own_was) / d : 0;        // of the whole PC, like Task Manager
    double pc_pct = d > 0 ? 100.0 * (double)(busy - busy_was) / d : 0;
    int first = all_was == 0;
    own_was = own; busy_was = busy; all_was = all;
    if (first) return;                                                       // one reading says nothing yet
    PROCESS_MEMORY_COUNTERS mem;
    memset(&mem, 0, sizeof mem);
    mem.cb = sizeof mem;
    K32GetProcessMemoryInfo(GetCurrentProcess(), &mem, sizeof mem);
    MEMORYSTATUSEX ram;
    memset(&ram, 0, sizeof ram);
    ram.dwLength = sizeof ram;
    GlobalMemoryStatusEx(&ram);
    wchar_t t[96];
    swprintf(t, 96, L"island  %.1f%% cpu  %d MB       PC  %.0f%% cpu  %.1f GB", own_pct,
             (int)(mem.WorkingSetSize / 1048576), pc_pct, (double)(ram.ullTotalPhys - ram.ullAvailPhys) / 1073741824.0);
    if (wcscmp(t, stats_text) != 0) { wcscpy(stats_text, t); stats_rev++; }
}

static int app_tick(void) {                                             // 1 = it drew something
    // ---------- the real clock ----------
    double now_ms = app_now_ms();
    if (tick_last_ms == 0) tick_last_ms = now_ms;
    float dt = (float)(now_ms - tick_last_ms) / 1000.0f;
    tick_last_ms = now_ms;
    if (dt < 0.0005f) dt = 0.0005f;      // never zero: the springs divide by it
    static int slept = 0;                // the last tick ended asleep
    if (dt > 1.0f) dt = 1.0f;
    float real = dt;                     // the clock follows real time...
    if (slept || dt > 1.0f / 30.0f) dt = 1.0f / 60.0f + (slept ? 0 : 1.0f / 60.0f);   // ...the motion never jumps
    else if (dt > 0.0145f && dt < 0.0185f) dt = 1.0f / 60.0f;                         // a normal frame: even steps look smoother
    clock_t_ += real;
    int ticks60 = (int)(real * 60.0f + 0.5f);
    app_cable(ticks60 < 1 ? 1 : ticks60);
    int open_now = panel_goal > 0;
    app_spring(&pill_w, &speed_w, goal_w, open_now ? 26.0f : SPRING_QUICK, open_now ? 0.9f : SPRING_BOUNCE, dt);
    app_spring(&pill_h, &speed_h, goal_h, SPRING_QUICK, SPRING_BOUNCE, dt);
    if (pill_w < pill_h) pill_w = pill_h;                               // never thinner than a circle
    if (big && clock_t_ > close_at) big = 0;                            // shown long enough: shrink back

    // where is the mouse? (we ask, instead of waiting to be told, so it also works while you drag a file over the island)
    POINT cur;
    GetCursorPos(&cur);
    int wx = cur.x - win_x, wy = cur.y - win_y;       // the pointer, in our own pixels
    mouse_x = wx; mouse_y = wy;
    Hit under = panel_hit_test(mouse_x, mouse_y);
    int on_menu = menu_open && mouse_x >= menu_x && mouse_x < menu_x + MENU_W
                               && mouse_y >= menu_y && mouse_y < menu_y + MENU_H;   // the menu is part of the island too
    // the card sits beside the pointer, outside the panel - it is part of the island too
    int on_card = preview_fade > 0.01f && pv_cur
                  && wx >= pv_x - 4 && wx < pv_x + PREVIEW + 4
                  && wy >= pv_y - 4 && wy < pv_y + PREVIEW + 4;
    if (under.kind == HIT_NONE && !on_menu) {
        if (menu_open) menu_close();                                  // the mouse left everything: the menu goes first
        mouse_x = mouse_y = -1;
    }
    if (under.kind != HIT_NONE || on_menu) leave_at = clock_t_ + (drag_active ? 0.0f : LEAVE_GRACE);   // carrying a file: close at once
    int open = under.kind != HIT_NONE || on_menu || clock_t_ < leave_at;   // hovering out closes it, selection or not
    menu_hover = on_menu ? menu_item_at(mouse_x, mouse_y) : -1;
    if (open && !panel_open) scan_at = 0;                               // just opened: read the folders now
    panel_open = open;
    if (open && (scan_at == 0 || (clock_t_ >= scan_at && panel_h == panel_goal))) { panel_rescan(); scan_at = clock_t_ + RESCAN_SECONDS; }
    panel_goal = open ? panel_full_h() : 0;
    app_set_goal();
    if (open && goal_w < PANEL_W) goal_w = PANEL_W;                     // opening: go wide right away, not a tall thin box first

    // ---------- the island itself: it stays, but it goes quiet when you are away ----------
    float icx = W / 2.0f;
    int close_by = (wx >= icx - pill_w / 2 - 26 && wx <= icx + pill_w / 2 + 26 &&
                    wy >= TOP - 26 && wy <= TOP + pill_h + 26);        // you are right next to it
    int hot = isl_hot(cur.x, cur.y, screen_w);                       // the pointer is at the top of the screen
    int over = (under.kind != HIT_NONE || on_menu || on_card || close_by);
    int hold = drag_active || menu_open || big;                     // something must keep it lit
    isl_update(&island, over, hot, hold, clock_t_);
    isl_tick(&island, dt);
    island_bright = island.bright;

    // The pulse has its own clock, and it only runs while the island is LIT.
    // When the island dims, the pulse freezes - which is what lets the whole
    // thing sit still instead of animating for ever in the background.
    if (island.bright > GR_DIM + 0.02f) pulse_t_ += dt;

    // ---------- the drag: press a file row, move, and the file lifts off ----------
    if (gesture.armed && !drag_active) {
        if (!(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) gr_release(&gesture);     // let go somewhere we did not see it
        else if (gr_move(&gesture, cur.x, cur.y)) {
            const wchar_t *base = wcsrchr(press_path, L'\\');
            drag_active = 1;
            wcsncpy(drag_name, base ? base + 1 : press_path, 127);
            drag_name[127] = 0;
            PostMessageW(win, WM_ISLAND_DRAG, 0, 0);          // not from here: the drag runs this tick again while it lasts
        }
    }

    // the numbers in the pill: once a second, and only while you can see them
    static float stats_at = 0;
    if (!open) stats_at = 0;
    else if (stats_at == 0 || clock_t_ >= stats_at) { stats_update(); stats_at = clock_t_ + 1.0f; }

    // opening has a touch of bounce, closing has none
    app_spring(&panel_h, &panel_speed, panel_goal, open ? 17.0f : 24.0f, open ? 0.86f : 1.0f, dt);
    if (!open && panel_h < 0.5f) panel_h = panel_speed = 0;

    // the preview card: rest on a file row for a moment and it shows you what the file is
    //
    // The order matters: take what finished FIRST, then ask for the file under the mouse.
    // Asking never throws a finished result away, so nothing can be lost between the two.
    int want_preview = 0;
    if (under.kind == HIT_FILE && !menu_open && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {    // not while you click or drag
        if (under.section != pv_section || under.row != pv_row) {
            pv_section = under.section; pv_row = under.row;
            pv_since = clock_t_; pv_loaded = 0;                   // the old card stays up until the new one is ready
        }
        Preview *done = preview_poll();                          // did one finish in the background?
        if (done) {
            wchar_t want[MAX_PATH * 2 + 2];
            panel_file_path(under.section, under.row, want);
            if (wcscmp(done->path, want) == 0) { pv_cur = done; pv_loaded = 1; }   // and is it the file we are on?
        }
        if (clock_t_ - pv_since >= PREVIEW_DWELL) {
            if (!pv_loaded) {
                Preview *hit = preview_request(under.section, under.row);       // the cached picture, or the "loading" card
                if (hit) { pv_cur = hit; pv_loaded = 1; }
            }
            if (pv_cur) {
                preview_place(mouse_x, mouse_y);                // right beside the pointer
                want_preview = 1;
            }
        } else if (pv_cur) want_preview = 1;                     // still the previous file's card, for a moment
    } else { pv_section = pv_row = -1; pv_loaded = 0; }           // pv_cur stays, so the card fades out instead of popping
    float want_pf = want_preview ? 1.0f : 0.0f;
    preview_fade = app_fade(preview_fade, want_pf, 0.25f, dt);
    if (preview_fade < 0.01f) preview_fade = 0;

    int settled = fabsf(pill_w - goal_w) < 30 && fabsf(pill_h - goal_h) < 12;
    float want = (big && settled) ? 1.0f : 0.0f;                        // text fades in once it's open
    text_fade = app_fade(text_fade, want, want > text_fade ? 0.12f : 0.35f, dt);
    float want_panel = (open && panel_h > panel_full_h() * 0.25f) ? 1.0f : 0.0f;   // the words come in while the panel is still opening
    panel_fade = app_fade(panel_fade, want_panel, want_panel > panel_fade ? 0.18f : 0.22f, dt);   // fades out with the height

    // ---------- v3.1: would the next frame look any different? ----------
    // draw.c knows exactly what goes into a frame, so it answers. If nothing changed,
    // nothing is drawn and nothing is handed to Windows - also while the panel is open.
    hook_publish(panel_open || menu_open);
    int drew = draw_needed();
    if (drew) {
        double t_draw = app_now_ms();
        draw_frame();
        frame_ms = (float)(app_now_ms() - t_draw) - upload_ms;
    } else skipped_frames++;

    // dimmed and still: look around 8 times a second instead of 60
    int was_asleep = app_asleep;
    app_asleep = !island.awake && !open && !menu_open && !drag_active && !gesture.armed && !big &&
                 panel_h == 0 && preview_fade == 0 && text_fade == 0 && panel_fade == 0 &&
                 pill_w == goal_w && pill_h == goal_h && island.bright == island.goal;
    slept = app_asleep;
    if (was_asleep && !app_asleep) pace_last = app_now_ms();
    hud_tick(dt);
    return drew;
}

// Windows sends the mouse wheel to the window that has the keyboard focus, not to the one under the mouse.
// So we watch the wheel ourselves and take only the ones that happen over the island.
//
// v3.1: this kind of hook makes Windows ask us about EVERY mouse move, in EVERY program, and the mouse
// waits for the answer. It used to live on the drawing thread, so the whole PC's mouse waited for our
// drawing, our folder reading and our file copying. Now it has a thread of its own that does nothing
// else, and it is only installed while the panel or the menu is open.
#define WM_ISLAND_WHEEL (WM_APP + 1)      // hook thread -> island: the wheel turned over you
#define WM_HOOK_ON      (WM_APP + 2)      // island -> hook thread
#define WM_HOOK_OFF     (WM_APP + 3)
static DWORD hook_thread_id = 0;
static HANDLE hook_thread = NULL;
static volatile LONG hook_x0, hook_y0, hook_x1, hook_y1, hook_menu;   // where the island is, in screen pixels

static LRESULT CALLBACK app_wheel_hook(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && wp == WM_MOUSEWHEEL) {
        MSLLHOOKSTRUCT *m = (MSLLHOOKSTRUCT *)lp;
        if (hook_menu) return 1;                                       // nothing flips behind an open menu
        if (m->pt.x >= hook_x0 && m->pt.x < hook_x1 && m->pt.y >= hook_y0 && m->pt.y < hook_y1) {
            PostMessageW(win, WM_ISLAND_WHEEL, (WPARAM)(short)HIWORD(m->mouseData), MAKELPARAM(m->pt.x, m->pt.y));
            return 1;                                                  // and nobody else sees this wheel event
        }
    }
    return CallNextHookEx(NULL, code, wp, lp);
}

static DWORD WINAPI hook_main(LPVOID ready) {
    HHOOK hook = NULL;
    MSG m;
    PeekMessageW(&m, NULL, WM_USER, WM_USER, PM_NOREMOVE);             // make this thread's message queue exist
    SetEvent((HANDLE)ready);
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (m.message == WM_HOOK_ON && !hook)
            hook = SetWindowsHookExW(WH_MOUSE_LL, app_wheel_hook, GetModuleHandleW(NULL), 0);
        else if (m.message == WM_HOOK_OFF && hook) { UnhookWindowsHookEx(hook); hook = NULL; }
    }
    if (hook) UnhookWindowsHookEx(hook);
    return 0;
}

static void hook_start(void) {
    HANDLE ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    hook_thread = CreateThread(NULL, 0, hook_main, ready, 0, &hook_thread_id);
    if (hook_thread) {
        SetThreadPriority(hook_thread, THREAD_PRIORITY_HIGHEST);       // the mouse never waits behind other work
        WaitForSingleObject(ready, 2000);
    }
    CloseHandle(ready);
}

static void hook_stop(void) {
    if (!hook_thread) return;
    PostThreadMessageW(hook_thread_id, WM_QUIT, 0, 0);
    WaitForSingleObject(hook_thread, 1000);
    CloseHandle(hook_thread);
    hook_thread = NULL;
}

// tell the hook thread where the island is now (it must never have to ask)
static void hook_publish(int on) {
    static int is_on = 0;
    float box_h = pill_h + (panel_h > 0.5f ? panel_h + 6 : 0);
    hook_x0 = (LONG)(win_x + W / 2.0f - pill_w / 2);
    hook_x1 = (LONG)(win_x + W / 2.0f + pill_w / 2);
    hook_y0 = win_y + TOP;
    hook_y1 = (LONG)(win_y + TOP + box_h);
    hook_menu = menu_open;
    if (on == is_on || !hook_thread) return;
    is_on = on;
    PostThreadMessageW(hook_thread_id, on ? WM_HOOK_ON : WM_HOOK_OFF, 0, 0);
}

static void app_wheel_at(int sx, int sy, int delta) {                  // the wheel turned here (screen pixels)
    if (menu_open) return;
    int x = sx - win_x, y = sy - win_y;
    Hit hit = panel_hit_test(x, y);
    int s = hit.kind == HIT_PANEL ? panel_section_at(y) : hit.section;  // in a gap or the footer: the section it belongs to
    if (hit.kind != HIT_NONE && panel_open && s >= 0) panel_turn_page(s, delta < 0 ? +1 : -1);   // wheel down = older files
}

// The window is only as big as the picture on it, so its top-left corner moves.
// A click arrives in window pixels: this turns it into canvas pixels, which never move.
static POINT app_msg_point(void) {
    DWORD at = GetMessagePos();                                        // screen pixels, from when it happened
    POINT p = { (short)LOWORD(at) - win_x, (short)HIWORD(at) - win_y };
    return p;
}

static LRESULT CALLBACK app_on_event(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TIMER:                                              // only when the main loop is not doing it: asleep, a drag, a dialog
        if (app_asleep || drag_active || app_now_ms() - tick_last_ms > 60) app_tick();
        return 0;
    case WM_LBUTTONDOWN: {
        POINT at = app_msg_point();
        int mx = at.x, my = at.y;
        if (menu_open) {                                    // a menu is up: run what was clicked, or put it away
            int item = menu_item_at(mx, my);
            int s = panel_section_at(my);
            if (s < 0) s = 0;
            if (item >= 0 && menu_item_enabled(item)) menu_run(item, s);
            menu_close();
            return 0;
        }
        Hit hit = panel_hit_test(mx, my);
        if (hit.kind == HIT_SHOT) { actions_take_screenshot(); return 0; }   // the camera button
        int ctrl = GetKeyState(VK_CONTROL) & 0x8000, shift = GetKeyState(VK_SHIFT) & 0x8000;
        if (hit.kind == HIT_FILE) {                             // click = select, like a file explorer
            if (ctrl) panel_select_toggle(hit.section, hit.row);
            else if (shift && sel_last_s == hit.section && sel_last_row >= 0) panel_select_range(hit.section, sel_last_row, hit.row);
            else panel_select_only(hit.section, hit.row);
            gr_press(&gesture, at.x + win_x, at.y + win_y, hit.section, hit.row);   // a press that moves is a drag
            panel_file_path(hit.section, hit.row, press_path);      // and the file it was, as it was then
            SetCapture(h);                                          // so we hear you let go, even off the island
        }
        else if (hit.kind == HIT_PREV) panel_turn_page(hit.section, -1);
        else if (hit.kind == HIT_NEXT) panel_turn_page(hit.section, +1);
        else if (hit.kind == HIT_PILL && line_count) { if (big) big = 0; else app_open_for_a_while(); }   // nothing to show yet: stay small
        else if (hit.kind == HIT_PANEL) panel_select_clear();            // the empty parts of the panel clear the selection
        return 0;
    }
    case WM_COPYDATA: {                                         // island.exe --notify "hello", from any terminal
        COPYDATASTRUCT *cd = (COPYDATASTRUCT *)lp;
        char text[MAX_MSG + 1];
        if (!cd || cd->dwData != NOTIFY_TAG || !cd->lpData || cd->cbData == 0) return FALSE;
        DWORD n = cd->cbData < MAX_MSG ? cd->cbData : MAX_MSG;
        memcpy(text, cd->lpData, n);
        text[n] = 0;
        app_show_message(text);
        app_asleep = 0;
        return TRUE;
    }
    case WM_MOUSEMOVE:   app_asleep = 0; return 0;               // you reached for it: wake up now, not on the next timer
    case WM_ISLAND_DRAG: {
        wchar_t path[MAX_PATH * 2 + 2];
        wcscpy(path, press_path);
        ReleaseCapture();
        SetTimer(win, 1, TIMER_DRAG, NULL);                     // the main loop is not running during a drag: the timer is
        int r = oledrag_run(path);                              // comes back when you let go
        SetTimer(win, 1, TIMER_SLOW, NULL);
        drag_active = 0;
        gr_release(&gesture);
        app_status(r > 0 ? L"copied" : r == 0 ? L"drag cancelled" : L"could not start the drag");
        return 0;
    }
    case WM_LBUTTONUP: {                                       // the button came up: a click, not a drag
        ReleaseCapture();
        gr_release(&gesture);
        return 0;
    }
    case WM_LBUTTONDBLCLK: {                                    // double-click = open
        if (menu_open) return 0;
        POINT at = app_msg_point();
        Hit hit = panel_hit_test(at.x, at.y);
        if (hit.kind == HIT_FILE) actions_open(hit.section, hit.row);
        return 0;
    }
    case WM_MOUSEWHEEL:   app_wheel_at((short)(lp & 0xFFFF), (short)((lp >> 16) & 0xFFFF), (short)(wp >> 16)); return 0;
    case WM_ISLAND_WHEEL: app_wheel_at((short)(lp & 0xFFFF), (short)((lp >> 16) & 0xFFFF), (short)wp); return 0;
    case WM_DROPFILES:   actions_files_dropped((HDROP)wp); return 0;
    case WM_RBUTTONDOWN: {                                             // right-click = the same actions, on the mouse
        POINT at = app_msg_point();
        int mx = at.x, my = at.y;
        if (menu_open) { menu_close(); return 0; }
        Hit hit = panel_hit_test(mx, my);
        if (hit.kind == HIT_FILE && !panel_is_selected(hit.section, hit.row)) panel_select_only(hit.section, hit.row);
        menu_open_at(mx, my);
        return 0;
    }
    case WM_KEYDOWN: {
        int ctrl = GetKeyState(VK_CONTROL) & 0x8000;
        int s = panel_section_at(mouse_y);                            // the section the mouse is in
        if (s < 0) s = 0;
        if (wp == VK_F3) { hud_on = !hud_on; app_content_changed(); return 0; }   // the debug numbers
        else if (wp == VK_ESCAPE) {                                        // menu first, then the selection, then the island
            if (menu_open) menu_close();
            else if (sel_count) panel_select_clear();
            else DestroyWindow(h);
        }
        else if (wp == VK_DELETE) actions_delete_selected();
        else if (ctrl && (wp == 'C' || wp == 'X')) {
            if (actions_clipboard_put(wp == 'X')) {
                wchar_t msg[64];
                swprintf(msg, 64, L"%s %d file%s", wp == 'X' ? L"cut" : L"copied", sel_count, sel_count == 1 ? L"" : L"s");
                app_status(msg);
            }
        }
        else if (ctrl && wp == 'V') actions_clipboard_paste(s);
        else if (ctrl && wp == 'A') panel_select_page(s);
        else if (wp == VK_NEXT || wp == VK_RIGHT) panel_turn_page(s, +1);   // PageDown / Right = older page
        else if (wp == VK_PRIOR || wp == VK_LEFT) panel_turn_page(s, -1);   // PageUp / Left = newer page
        return 0;
    }
    case WM_DESTROY:     hook_stop();
                        PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// find another island, and (if asked) ask it to close
static HWND g_island_hwnd = NULL;
static BOOL CALLBACK island_enum(HWND h, LPARAM close_it) {
    WCHAR cls[64];
    if (GetClassNameW(h, cls, 64) && wcscmp(cls, L"hellow_meow_island") == 0) {
        g_island_hwnd = h;
        if (close_it) PostMessageW(h, WM_CLOSE, 0, 0);
        return FALSE;                                // one is enough
    }
    return TRUE;
}

// "island.exe --notify hello": hand the words to the island that is already on screen, and leave.
// 0 = shown, 1 = there is no island. (-1 = this is not that kind of start)
static int notify_and_leave(void) {
    int n = 0, answer = -1;
    wchar_t **arg = CommandLineToArgvW(GetCommandLineW(), &n);
    if (arg && n >= 2 && wcscmp(arg[1], L"--notify") == 0) {
        HWND there = FindWindowW(L"hellow_meow_island", NULL);
        char text[MAX_MSG * 3 + 1];
        int len = n >= 3 ? WideCharToMultiByte(CP_UTF8, 0, arg[2], -1, text, sizeof text, NULL, NULL) : 0;
        answer = 1;
        if (there && len > 1) {
            COPYDATASTRUCT cd = { NOTIFY_TAG, (DWORD)(len - 1), text };
            DWORD_PTR shown = 0;
            if (SendMessageTimeoutW(there, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 2000, &shown) && shown) answer = 0;
        }
    }
    if (arg) LocalFree(arg);
    return answer;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show) {
    (void)prev; (void)cmd; (void)show;
    int said = notify_and_leave();
    if (said >= 0) return said;
    // Only one pill at a time. If one is already open, THIS copy takes its place:
    // the old one is asked to close and we wait for it to go.
    // (Before this, the new copy left quietly at the mutex and the island looked
    //  like it had never started - the old one was still running, but invisible.)
    g_island_hwnd = NULL;
    EnumWindows(island_enum, 1);                     // ask any old island to close
    if (g_island_hwnd) {
        for (int i = 0; i < 40; i++) {               // up to 2 s for it to go
            Sleep(50);
            g_island_hwnd = NULL;
            EnumWindows(island_enum, 0);
            if (!g_island_hwnd) break;
        }
    }
    for (int i = 0; i < 40; i++) {                   // and for the mutex to be free
        HANDLE m = CreateMutexW(NULL, FALSE, L"maddis_island_only_one");
        BOOL taken = (GetLastError() == ERROR_ALREADY_EXISTS);
        CloseHandle(m);
        if (!taken) break;
        Sleep(50);
    }
    CreateMutexW(NULL, FALSE, L"maddis_island_only_one");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    SetProcessDPIAware();                                                // sharp on high-res screens
    OleInitialize(NULL);                                                  // the shell's thumbnail maker needs this
    preview_init();                                                       // the thread that reads the previews
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);                                    // turn on Windows networking

    WNDCLASSW wc = { 0 };
    wc.style = CS_DBLCLKS;                                                // we need double-click messages
    wc.lpfnWndProc = app_on_event;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_HAND);
    wc.lpszClassName = L"hellow_meow_island";
    RegisterClassW(&wc);

    // how many file rows fit on this screen? (fewer on a short one, so the home folder is never cut off)
    screen_w = GetSystemMetrics(SM_CXSCREEN);
    screen_h = GetSystemMetrics(SM_CYSCREEN);
    int free_h = screen_h - 4 - TOP - 6 - MSG_MAX_H - FOOT_H - 14 - SECTIONS * HEAD_H;
    rows_per_page = free_h / (SECTIONS * ROW_H);
    if (rows_per_page > PER_PAGE) rows_per_page = PER_PAGE;
    if (rows_per_page < 3) rows_per_page = 3;
    H = (int)(TOP + MSG_MAX_H + 6 + panel_full_h() + 8);
    if (H < TOP + PREVIEW + 12) H = TOP + PREVIEW + 12;                   // always room for the preview card
    if (H > screen_h - 4) H = screen_h - 4;
    if (H < 180) H = 180;

    win_x = (screen_w - W) / 2; win_y = 4;
    win = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,   // see-through, on top, no taskbar
                          wc.lpszClassName, L"", WS_POPUP,                       // no frame at all
                          win_x, win_y, W, H, NULL, NULL, inst, NULL);
    DragAcceptFiles(win, TRUE);                                          // you can drop files on it
    hook_start();                                                        // the wheel, even without focus

    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H;                                          // top row first
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    canvas = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(canvas, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    SelectObject(canvas, bmp);
    draw_init();
    app_load_fonts();                                                        // Inter, if it came with us
    const wchar_t *ui      = have_inter ? L"Inter"          : L"Segoe UI";
    const wchar_t *ui_med  = have_inter ? L"Inter Medium"   : L"Segoe UI";
    const wchar_t *ui_semi = have_inter ? L"Inter SemiBold" : L"Segoe UI";
    int w_med  = have_inter ? FW_NORMAL : FW_SEMIBOLD;      // Inter's weights are families of their own
    int w_semi = have_inter ? FW_NORMAL : FW_SEMIBOLD;
    mono = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FIXED_PITCH, L"Consolas");
    font = CreateFontW(-20, 0, 0, 0, w_semi, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, ui_semi);
    font_row = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, ui);
    font_head = CreateFontW(-15, 0, 0, 0, w_semi, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, ui_semi);
    font_foot = CreateFontW(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, ui);
    font_pv = CreateFontW(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FIXED_PITCH, L"Consolas");      // a .txt preview stays monospaced
    font_badge = CreateFontW(-11, 0, 0, 0, w_med, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, ui_med);

    panel_find_folder(0, &id_downloads,   L"\\Downloads");
    panel_find_folder(1, &id_screenshots, L"\\Pictures\\Screenshots");
    panel_find_folder(2, &id_profile,     L"");

    app_load_icon();                                                         // dot.png next to island.exe, if there is one
    isl_init(&island);                                                       // it starts lit
    gr_init(&gesture);
    app_show_message("v3.3 - press a file row and drag it out");           // and it says hello, so it is never just there
    app_set_goal();
    draw_frame();
    ShowWindow(win, SW_SHOWNOACTIVATE);                                  // AND IT IS SHOWN - a window that is never
    pace_init();                                                         // shown runs, but nobody ever sees it

    MSG m;
    SetTimer(win, 1, TIMER_SLOW, NULL);                                  // the heartbeat while asleep, or while a dialog is up
    for (int quit = 0; !quit; ) {
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { quit = 1; break; }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (quit) break;
        if (app_asleep) WaitMessage();                                   // costs nothing until something happens
        else pace_wait(app_tick());                                      // one frame, then wait for the next refresh
    }
    app_disconnect();
    preview_shutdown();                                                  // stop the preview thread
    WSACleanup();
    return 0;
}

