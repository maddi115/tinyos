// island.c - a floating black pill at the top of your screen.
// It starts small (just your picture), grows to show whatever maddis-os sends it,
// then shrinks back by itself after a few seconds (click it to see the last message again).
// A message can have several lines (maddis-os puts a 0x1F between them): those are shown
// in a typewriter font, so ASCII art like the maddis-os logo looks right.
// No window frame, no taskbar button. Always on top.
//
//   left-click   = show the last message again / shrink
//   right-click  = close
//   Esc          = close
//
// The dot:  green = connected to maddis-os,  grey = waiting for maddis-os.
// Your own picture: put a file called dot.png next to island.exe and it replaces the dot,
//                   cut into a circle (full color = connected, faded = waiting).
// maddis-os talks to us through its second serial port (COM2), which QEMU puts on localhost:4444.
// In maddis-os, type:  notify hello there
//
// Build (in Ubuntu):  x86_64-w64-mingw32-gcc -O2 -s island.c -o island.exe -mwindows -lgdi32 -lws2_32 -lgdiplus
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <objidl.h>               // (needed by gdiplus.h)
#include <gdiplus.h>              // Windows' picture loader (for dot.png)
#include <math.h>
#include <string.h>
#include <wchar.h>

#define W 640                    // the invisible canvas; the pill is drawn inside it
#define H 170                    // tall enough for a 6-line message
#define TOP 6                    // the pill hangs from the top, like the real Dynamic Island
#define PORT 4444
#define MAX_MSG 480
#define MAX_LINES 8
#define SHOW_SECONDS 5.0f        // how long a message stays open

static HWND win;
static HDC canvas;
static unsigned *px;             // the pixels we draw: 0xAARRGGBB
static HFONT font, mono;          // normal text, and a typewriter font for ASCII art

// the pill's size right now, where it wants to be, and how fast it's moving
static float pill_w = 36, pill_h = 36, goal_w, goal_h, speed_w = 0, speed_h = 0;
static float text_fade = 0, clock_t_ = 0, msg_w = 290, msg_h = 46, close_at = 0;
static int big = 0;                       // start small: nothing to show yet
static wchar_t message[MAX_MSG + 1] = L"";
static wchar_t *lines[MAX_LINES];         // the message split into lines
static int line_count = 0, line_h = 16;

// ---------- the cable to maddis-os ----------
static SOCKET sock = INVALID_SOCKET;
static int connected = 0, connecting = 0, wait_ticks = 0;
static char inbuf[1024];
static int inlen = 0;

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

// ---------- your picture (dot.png), shrunk once into a small square ----------
#define ICON 64
static float icon[ICON * ICON][4];          // premultiplied: alpha, red, green, blue (0..1)
static int have_icon = 0;

static void load_icon(void) {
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
}

// read the picture at any position (smoothly blending the 4 nearest pixels)
static void icon_at(float u, float v, float out[4]) {
    u = clampf(u, 0, ICON - 1.001f); v = clampf(v, 0, ICON - 1.001f);
    int x = (int)u, y = (int)v; float fx = u - x, fy = v - y;
    for (int k = 0; k < 4; k++)
        out[k] = icon[y * ICON + x][k] * (1 - fx) * (1 - fy) + icon[y * ICON + x + 1][k] * fx * (1 - fy)
               + icon[(y + 1) * ICON + x][k] * (1 - fx) * fy + icon[(y + 1) * ICON + x + 1][k] * fx * fy;
}

static void set_goal(void) {
    if (big) { goal_w = msg_w; goal_h = msg_h; }   // open: shows the text
    else     { goal_w = 120;   goal_h = 36; }      // small: just the picture
}

static void open_for_a_while(void) { big = 1; close_at = clock_t_ + SHOW_SECONDS; set_goal(); }

// show a new message: split it into lines, measure it, then make the pill pop to fit it
static void show_message(const char *text) {
    int n = MultiByteToWideChar(CP_UTF8, 0, text, -1, message, MAX_MSG);
    if (n <= 0) return;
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
    if (line_count > 1) { msg_w = clampf(widest + 46 + 30, 160, W - 20); msg_h = clampf(line_count * line_h + 26.0f, 46, H - TOP - 20); }
    else                { msg_w = clampf(widest + 90, 160, W - 20);      msg_h = 46; }
    open_for_a_while();
    speed_h += 7;                                // a little "pop" so you notice it
    text_fade = 0;
}

static void disconnect(void) {
    if (sock != INVALID_SOCKET) closesocket(sock);
    sock = INVALID_SOCKET;
    connected = connecting = 0;
    wait_ticks = 60;                             // try again in about a second
    inlen = 0;
}

// called every frame: connect if we can, read any new lines
static void cable(void) {
    if (sock == INVALID_SOCKET) {
        if (wait_ticks > 0) { wait_ticks--; return; }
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
            if (FD_ISSET(sock, &ex)) { disconnect(); return; }
            connecting = 0; connected = 1;
        } else if (--wait_ticks <= 0) disconnect();
        return;
    }
    for (;;) {                                   // read whatever maddis-os sent
        int n = recv(sock, inbuf + inlen, (int)sizeof inbuf - 1 - inlen, 0);
        if (n == 0) { disconnect(); return; }    // maddis-os turned off
        if (n < 0) { if (WSAGetLastError() != WSAEWOULDBLOCK) disconnect(); return; }
        inlen += n;
        inbuf[inlen] = 0;
        char *nl;
        while ((nl = memchr(inbuf, '\n', inlen)) != NULL) {   // one line = one message
            *nl = 0;
            if (nl > inbuf && nl[-1] == '\r') nl[-1] = 0;
            if (inbuf[0]) show_message(inbuf);
            int used = (int)(nl - inbuf) + 1;
            memmove(inbuf, nl + 1, inlen - used);
            inlen -= used;
        }
        if (inlen >= (int)sizeof inbuf - 1) inlen = 0;          // a line that never ends: drop it
    }
}

// move toward the goal like a spring (overshoots a little, then settles = the bounce)
static void spring(float *now, float *speed, float goal) {
    *speed += (goal - *now) * 0.16f;
    *speed *= 0.70f;
    *now += *speed;
}

static void draw(void) {
    memset(px, 0, W * H * 4);

    float cx = W / 2.0f, cy = TOP + pill_h / 2;                          // hangs from the top
    float left = cx - pill_w / 2, right = cx + pill_w / 2;
    float corner = pill_h / 2 < 24 ? pill_h / 2 : 24;                    // small = a pill, tall = rounded box
    float zone = pill_h < 46 ? pill_h : 46;                              // the space on the left for the picture

    // 1) the text, white on black, using Windows' own font drawing
    if (text_fade > 0.01f && line_count > 0) {
        SetBkMode(canvas, TRANSPARENT);
        SetTextColor(canvas, RGB(255, 255, 255));
        if (line_count == 1) {
            SelectObject(canvas, font);
            RECT box = { (LONG)(left + zone * 0.9f), (LONG)(cy - 20), (LONG)(right - zone * 0.5f), (LONG)(cy + 20) };
            DrawTextW(canvas, lines[0], -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP | DT_END_ELLIPSIS);
        } else {                                                         // ASCII art: typewriter font, lined up left
            SelectObject(canvas, mono);
            float y0 = cy - line_count * line_h / 2.0f;
            for (int i = 0; i < line_count; i++) {
                RECT box = { (LONG)(left + zone + 6), (LONG)(y0 + i * line_h), (LONG)(right - 12), (LONG)(y0 + (i + 1) * line_h) };
                DrawTextW(canvas, lines[i], -1, &box, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOCLIP | DT_NOPREFIX);
            }
        }
        GdiFlush();
    }

    // the pulsing dot on the left: green = connected to maddis-os, grey = waiting
    float dot_x = left + zone / 2, dot_r = 5.0f + 1.2f * sinf(clock_t_ * 3.0f);
    float icon_size = zone * 0.66f * (1.0f + 0.04f * sinf(clock_t_ * 3.0f));     // your picture, gently pulsing
    float icon_left = dot_x - icon_size / 2, icon_top = cy - icon_size / 2;
    float icon_strength = connected ? 1.0f : 0.35f;                               // faded while waiting
    float dot_R = connected ? 48 : 120, dot_G = connected ? 209 : 120, dot_B = connected ? 88 : 120;

    // 2) every pixel: is it inside the pill? (smooth edges, no jaggies)
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            unsigned *p = &px[y * W + x];
            float fx = x + 0.5f, fy = y + 0.5f;
            // distance to the edge of a rounded box (a pill when it's small)
            float qx = fabsf(fx - cx) - (pill_w / 2 - corner), qy = fabsf(fy - cy) - (pill_h / 2 - corner);
            float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
            float d = sqrtf(ox * ox + oy * oy) + (in < 0 ? in : 0) - corner;
            float inside = clampf(0.5f - d, 0, 1);                       // 1 = inside, 0 = outside
            if (inside <= 0) { *p = 0; continue; }

            float txt = ((*p >> 16) & 255) / 255.0f * text_fade;         // how much text is on this pixel
            float dd = sqrtf((fx - dot_x) * (fx - dot_x) + (fy - cy) * (fy - cy)) - dot_r;
            float dot = clampf(0.5f - dd, 0, 1);

            if (have_icon) dot = 0;                                      // your picture replaces the dot
            float R = txt * 255 * (1 - dot) + dot_R * dot;              // black pill + white text + the dot
            float G = txt * 255 * (1 - dot) + dot_G * dot;
            float B = txt * 255 * (1 - dot) + dot_B * dot;
            if (have_icon && fx >= icon_left && fx < icon_left + icon_size && fy >= icon_top && fy < icon_top + icon_size) {
                float c[4];
                float to_mid = sqrtf((fx - dot_x) * (fx - dot_x) + (fy - cy) * (fy - cy));
                float round = clampf(icon_size / 2 - to_mid + 0.5f, 0, 1);  // cut it into a circle, smooth edge
                icon_at((fx - icon_left) / icon_size * ICON - 0.5f, (fy - icon_top) / icon_size * ICON - 0.5f, c);
                float k = icon_strength * round;
                float ia = c[0] * k;                                     // lay the picture on top
                R = c[1] * k * 255 + R * (1 - ia);
                G = c[2] * k * 255 + G * (1 - ia);
                B = c[3] * k * 255 + B * (1 - ia);
            }
            float a = inside;                                            // Windows wants "premultiplied" colors
            *p = ((unsigned)(a * 255) << 24) | ((unsigned)(R * a) << 16) | ((unsigned)(G * a) << 8) | (unsigned)(B * a);
        }
    }

    // 3) hand the picture to Windows. Clear pixels are see-through AND click-through.
    POINT from = { 0, 0 };
    SIZE size = { W, H };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(win, NULL, NULL, &size, canvas, &from, 0, &blend, ULW_ALPHA);
}

static void tick(void) {
    clock_t_ += 0.016f;
    cable();
    spring(&pill_w, &speed_w, goal_w);
    spring(&pill_h, &speed_h, goal_h);
    if (pill_w < pill_h) pill_w = pill_h;                                // never thinner than a circle
    if (big && clock_t_ > close_at) { big = 0; set_goal(); }             // shown long enough: shrink back
    int settled = fabsf(pill_w - goal_w) < 30 && fabsf(pill_h - goal_h) < 12;
    float want = (big && settled) ? 1.0f : 0.0f;                         // text fades in once it's open
    text_fade += (want - text_fade) * (want > text_fade ? 0.12f : 0.35f);
    draw();
}

static LRESULT CALLBACK on_event(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TIMER:       tick(); return 0;
    case WM_LBUTTONDOWN:                                                 // nothing to show yet: stay small
        if (line_count) { if (big) { big = 0; set_goal(); } else open_for_a_while(); }
        return 0;
    case WM_RBUTTONDOWN: DestroyWindow(h); return 0;
    case WM_KEYDOWN:     if (wp == VK_ESCAPE) DestroyWindow(h); return 0;
    case WM_DESTROY:     PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show) {
    (void)prev; (void)cmd; (void)show;
    // only one pill at a time: if one is already open, this copy quietly leaves
    CreateMutexW(NULL, FALSE, L"maddis_island_only_one");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    SetProcessDPIAware();                                                // sharp on high-res screens
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);                                    // turn on Windows networking

    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = on_event;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_HAND);
    wc.lpszClassName = L"hellow_meow_island";
    RegisterClassW(&wc);

    int screen_w = GetSystemMetrics(SM_CXSCREEN);
    win = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,   // see-through, on top, no taskbar
                          wc.lpszClassName, L"", WS_POPUP,                       // no frame at all
                          (screen_w - W) / 2, 4, W, H, NULL, NULL, inst, NULL);

    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H;                                          // top row first
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    canvas = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(canvas, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    SelectObject(canvas, bmp);
    mono = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FIXED_PITCH, L"Consolas");
    font = CreateFontW(-20, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");

    load_icon();                                                         // dot.png next to island.exe, if there is one
    set_goal();
    draw();
    ShowWindow(win, SW_SHOWNOACTIVATE);
    SetTimer(win, 1, 16, NULL);                                          // about 60 frames a second

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    disconnect();
    WSACleanup();
    return 0;
}
