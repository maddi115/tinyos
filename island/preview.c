// preview.c - the 300 x 300 preview card: which files get one, and how the
//           picture, the video frame or the text is read.
//
// Reading a file happens on its own thread: a 19 MB screenshot takes long enough to
// freeze the animation. The hand-off between that thread and the UI is the part that
// used to break, so the rules now live in one place (pvstate.c) and every shared thing
// is touched under one lock.

#include "island.h"
#include "pvstate.h"
#include <stdlib.h>

// IShellItemImageFactory, written out so the program needs no GUID library (this is IID_IShellItemImageFactory)
static const IID iid_shell_image = { 0xbcc18b79, 0xba16, 0x442f, { 0x80, 0xc4, 0x8a, 0x59, 0xc3, 0x0c, 0x46, 0x3b } };


// =====================================================================
// WHICH FILES GET A CARD
// =====================================================================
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

// which kind of preview can this file get? (a plain decision, so it is easy to test)
int preview_kind_of(const wchar_t *name) {
    static const wchar_t *const images[] = { L"png", L"jpg", L"jpeg", L"gif", L"bmp", L"tif", L"tiff", L"webp", L"ico", NULL };
    static const wchar_t *const videos[] = { L"mp4", L"mkv", L"mov", L"avi", L"wmv", L"webm", L"m4v", L"mpg", L"mpeg", NULL };
    for (int i = 0; images[i]; i++) if (preview_ends_ci(name, images[i])) return PV_IMAGE;
    for (int i = 0; videos[i]; i++) if (preview_ends_ci(name, videos[i])) return PV_VIDEO;
    if (preview_ends_ci(name, L"txt")) return PV_TEXT;
    return PV_NONE;
}


// =====================================================================
// THE CACHE: the pictures we keep, so the same file is read only once
// =====================================================================
static Preview previews[PREVIEW_CACHE];
static unsigned long long preview_clock = 0;
static Preview pv_placeholder;                    // the card shown while a file is still being read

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


// =====================================================================
// READING A FILE (this all happens on the worker thread)
// =====================================================================

// "is this job still the one we want?" - the worker asks this between the stages of a
// decode, so moving the mouse away stops the work instead of running it to the end
typedef int (*pv_alive)(unsigned long long gen);

// a picture: shrink it with Windows' own picture engine, then copy the pixels
static void preview_take_gdiplus(Preview *pv, GpBitmap *bmp, UINT w, UINT h) {
    if (w == 0 || h == 0 || w > PREVIEW || h > PREVIEW) return;
    GpRect all = { 0, 0, (INT)w, (INT)h };
    BitmapData bits;
    if (GdipBitmapLockBits(bmp, &all, ImageLockModeRead, PixelFormat32bppARGB, &bits) != Ok) return;
    for (UINT y = 0; y < h; y++) {
        unsigned *row = (unsigned *)((char *)bits.Scan0 + (int)y * bits.Stride);
        for (UINT x = 0; x < w; x++) {
            unsigned c = row[x];
            unsigned char *o = &pv->img[(y * PREVIEW + x) * 4];
            o[0] = (unsigned char)(c >> 24); o[1] = (unsigned char)(c >> 16); o[2] = (unsigned char)(c >> 8); o[3] = (unsigned char)c;
        }
    }
    GdipBitmapUnlockBits(bmp, &bits);
    pv->w = (int)w; pv->h = (int)h; pv->premul = 0;
}

static int preview_load_image(const wchar_t *path, Preview *pv, pv_alive alive, unsigned long long gen) {
    GpBitmap *img = NULL;
    if (GdipCreateBitmapFromFile(path, &img) != Ok || !img) return 0;
    if (!alive(gen)) { GdipDisposeImage((GpImage *)img); return 0; }        // the mouse moved on: stop here
    UINT w = 0, h = 0;
    GdipGetImageWidth((GpImage *)img, &w);
    GdipGetImageHeight((GpImage *)img, &h);
    if (w == 0 || h == 0) { GdipDisposeImage((GpImage *)img); return 0; }
    int box = PREVIEW - 2 * PREVIEW_PAD;                       // the picture has to fit inside the card
    int tw = box, th = box;
    if (w > h) th = (int)((double)h * box / w); else tw = (int)((double)w * box / h);
    if (tw < 1) tw = 1;
    if (th < 1) th = 1;
    GpImage *thumb = NULL;
    if (GdipGetImageThumbnail((GpImage *)img, (UINT)tw, (UINT)th, &thumb, NULL, NULL) != Ok || !thumb) {
        GdipDisposeImage((GpImage *)img);
        return 0;
    }
    if (!alive(gen)) {                                           // the mouse moved on: do not even shrink it
        GdipDisposeImage(thumb); GdipDisposeImage((GpImage *)img);
        return 0;
    }
    UINT aw = 0, ah = 0;
    GdipGetImageWidth(thumb, &aw);
    GdipGetImageHeight(thumb, &ah);
    preview_take_gdiplus(pv, (GpBitmap *)thumb, aw, ah);
    GdipDisposeImage(thumb);
    GdipDisposeImage((GpImage *)img);
    return pv->w > 0;
}

// a video: ask the shell for the same still frame Explorer shows in its thumbnails
static int preview_load_video(const wchar_t *path, Preview *pv, pv_alive alive, unsigned long long gen) {
    IShellItemImageFactory *f = NULL;
    if (SHCreateItemFromParsingName(path, NULL, &iid_shell_image, (void **)&f) != S_OK || !f) return 0;
    SIZE want = { PREVIEW - 2 * PREVIEW_PAD, PREVIEW - 2 * PREVIEW_PAD };
    HBITMAP bmp = NULL;
    HRESULT hr = f->lpVtbl->GetImage(f, want, SIIGBF_BIGGERSIZEOK | SIIGBF_RESIZETOFIT, &bmp);
    f->lpVtbl->Release(f);
    if (hr != S_OK || !bmp) return 0;
    if (!alive(gen)) { DeleteObject(bmp); return 0; }            // the mouse moved on
    BITMAP bm;
    if (!GetObjectW(bmp, sizeof bm, &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) { DeleteObject(bmp); return 0; }
    int w = bm.bmWidth > PREVIEW ? PREVIEW : bm.bmWidth;
    int h = bm.bmHeight > PREVIEW ? PREVIEW : bm.bmHeight;
    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;                                 // top row first
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    static unsigned char tmp[PREVIEW * PREVIEW * 4];
    HDC dc = GetDC(NULL);
    int got = GetDIBits(dc, bmp, 0, (UINT)h, tmp, &bi, DIB_RGB_COLORS);
    ReleaseDC(NULL, dc);
    DeleteObject(bmp);
    if (got != h) return 0;
    int any_alpha = 0;
    for (int i = 0; i < w * h; i++) if (tmp[i * 4 + 3] != 255) { any_alpha = 1; break; }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const unsigned char *s = &tmp[(y * w + x) * 4];     // Windows gives blue, green, red, alpha
            unsigned char *o = &pv->img[(y * PREVIEW + x) * 4];
            o[0] = s[3]; o[1] = s[2]; o[2] = s[1]; o[3] = s[0];
        }
    pv->w = w; pv->h = h; pv->premul = any_alpha;
    return 1;
}

// a .txt: read the start of it, tidy it up, and let Windows wrap it into the card
static int preview_load_text(const wchar_t *path, Preview *pv, pv_alive alive, unsigned long long gen) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    static char buf[PREVIEW_TEXT_BYTES + 4];
    DWORD got = 0;
    int ok = ReadFile(h, buf, PREVIEW_TEXT_BYTES, &got, NULL);
    CloseHandle(h);
    if (!ok || !alive(gen)) return 0;
    const char *p = buf;
    int len = (int)got, n = 0;
    if (len >= 2 && (unsigned char)buf[0] == 0xFF && (unsigned char)buf[1] == 0xFE) {          // UTF-16
        p += 2; len -= 2;
        n = MultiByteToWideChar(1200, 0, p, len / 2, pv->text, PREVIEW_TEXT_CHARS);
    } else if (len >= 3 && (unsigned char)buf[0] == 0xEF && (unsigned char)buf[1] == 0xBB && (unsigned char)buf[2] == 0xBF) {   // UTF-8 with a mark
        p += 3; len -= 3;
        n = MultiByteToWideChar(CP_UTF8, 0, p, len, pv->text, PREVIEW_TEXT_CHARS);
    } else {
        n = MultiByteToWideChar(CP_UTF8, 0, p, len, pv->text, PREVIEW_TEXT_CHARS);
        if (n <= 0) n = MultiByteToWideChar(CP_ACP, 0, p, len, pv->text, PREVIEW_TEXT_CHARS);
    }
    if (n < 0) n = 0;
    pv->text[n] = 0;
    int w = 0;                                                  // Windows line ends and control characters only confuse the text drawer
    for (int i = 0; i < n; i++) {
        wchar_t c = pv->text[i];
        if (c == L'\r') { if (i + 1 < n && pv->text[i + 1] == L'\n') continue; c = L'\n'; }
        if (c == L'\t') c = L' ';
        if (c < 32 && c != L'\n') continue;
        pv->text[w++] = c;
    }
    pv->text[w] = 0;
    return 1;
}


// =====================================================================
// THE WORKER: one thread for the whole program
// =====================================================================

static CRITICAL_SECTION pv_lock;            // everything both threads touch
static int pv_lock_ready = 0;
static PvState pvst;                        // the rules of the hand-off
static Preview *pv_ready_result = NULL;     // a finished result, waiting to be collected
static HANDLE pv_wake = NULL;               // "there is work"
static HANDLE pv_stop = NULL;               // "stop"
static HANDLE pv_th = NULL;
static volatile LONG pv_stop_flag = 0;

// is this job still the one we want? (asked between the stages of a decode)
static int preview_alive(unsigned long long gen) {
    if (InterlockedCompareExchange(&pv_stop_flag, 0, 0) != 0) return 0;
    int ok;
    EnterCriticalSection(&pv_lock);
    ok = pv_wants(&pvst, gen);
    LeaveCriticalSection(&pv_lock);
    return ok;
}

static DWORD WINAPI pv_worker(LPVOID arg) {
    (void)arg;
    // Windows starts GDI+ and COM in every thread that uses them, so this thread has to
    // do it too - otherwise every picture and every video frame fails to load here.
    ULONG_PTR gdi_token = 0;
    GdiplusStartupInput gin = { 1, NULL, FALSE, FALSE };
    if (GdiplusStartup(&gdi_token, &gin, NULL) != Ok) return 1;
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    int com_ok = SUCCEEDED(com);

    for (;;) {
        HANDLE wait[2] = { pv_wake, pv_stop };
        DWORD r = WaitForMultipleObjects(2, wait, FALSE, INFINITE);
        if (r == WAIT_OBJECT_0 + 1) break;                 // time to stop
        if (r != WAIT_OBJECT_0) continue;

        wchar_t path[PV_PATH_MAX];
        unsigned long long gen = 0;
        EnterCriticalSection(&pv_lock);
        int got = pv_take_next(&pvst, path, &gen);
        LeaveCriticalSection(&pv_lock);
        if (!got) continue;

        Preview *tmp = (Preview *)calloc(1, sizeof(Preview));    // on the heap: 365 KB is too much for a stack
        if (!tmp) continue;
        preview_clear(tmp);
        tmp->used = 1;
        tmp->kind = preview_kind_of(path);
        wcsncpy(tmp->path, path, MAX_PATH * 2 - 1);
        tmp->path[MAX_PATH * 2 - 1] = 0;

        int ok = 0;
        if (preview_alive(gen)) {
            if (tmp->kind == PV_TEXT) ok = preview_load_text(path, tmp, preview_alive, gen);
            else if (tmp->kind == PV_IMAGE) ok = preview_load_image(path, tmp, preview_alive, gen);
            else if (tmp->kind == PV_VIDEO) ok = preview_load_video(path, tmp, preview_alive, gen);
        }

        // hand it over: the picture and the flag that says it is there move together
        EnterCriticalSection(&pv_lock);
        if (pv_wants(&pvst, gen)) {
            if (!ok) tmp->failed = 1;                       // it could not be read: the card says so
            pv_ready_result = tmp;                          // the picture first...
            tmp = NULL;
            pv_finish(&pvst, gen, 1);                       // ...then the flag that says it is there
        } else {
            pv_finish(&pvst, gen, 0);                       // the mouse moved on: nothing to show
        }
        LeaveCriticalSection(&pv_lock);
        free(tmp);
    }

    if (com_ok) CoUninitialize();
    GdiplusShutdown(gdi_token);
    return 0;
}


// =====================================================================
// WHAT THE UI SEES
// =====================================================================

void preview_init(void) {                              // start the worker (once, at startup)
    if (pv_lock_ready) return;
    InitializeCriticalSection(&pv_lock);
    pv_lock_ready = 1;
    pv_init(&pvst);
    pv_wake = CreateEventW(NULL, FALSE, FALSE, NULL);   // auto-reset: "there is work"
    pv_stop = CreateEventW(NULL, FALSE, FALSE, NULL);   // auto-reset: "stop"
    if (!pv_wake || !pv_stop) return;
    pv_th = CreateThread(NULL, 0, pv_worker, NULL, 0, NULL);
}

void preview_shutdown(void) {                          // stop the worker (at exit)
    if (!pv_lock_ready) return;
    InterlockedExchange(&pv_stop_flag, 1);              // the worker sees this between its stages
    if (pv_th) {
        SetEvent(pv_stop);
        if (WaitForSingleObject(pv_th, 5000) == WAIT_TIMEOUT) TerminateThread(pv_th, 0);
        CloseHandle(pv_th);
        pv_th = NULL;
    }
    if (pv_wake) { CloseHandle(pv_wake); pv_wake = NULL; }
    if (pv_stop) { CloseHandle(pv_stop); pv_stop = NULL; }
    EnterCriticalSection(&pv_lock);
    if (pv_ready_result) { free(pv_ready_result); pv_ready_result = NULL; }
    LeaveCriticalSection(&pv_lock);
    DeleteCriticalSection(&pv_lock);
    pv_lock_ready = 0;
}

static void preview_ask(const wchar_t *path) {         // ask for a file to be read
    if (!pv_lock_ready) return;
    EnterCriticalSection(&pv_lock);
    int wake = pv_request(&pvst, path);
    LeaveCriticalSection(&pv_lock);
    if (wake && pv_wake) SetEvent(pv_wake);             // asking never throws a finished result away
}

Preview *preview_poll(void) {                          // a finished picture, now in the cache
    Preview *res = NULL;
    EnterCriticalSection(&pv_lock);
    unsigned long long gen = 0;
    if (pv_collect(&pvst, &gen)) res = pv_ready_result;
    if (res) pv_ready_result = NULL;
    LeaveCriticalSection(&pv_lock);
    if (!res) return NULL;
    if (!res->used) { free(res); return NULL; }
    Preview *slot = preview_slot();                    // the picture on screen is never thrown away
    *slot = *res;
    free(res);
    slot->stamp = ++preview_clock;
    return slot;
}

Preview *preview_request(int s, int idx) {             // the cached picture, the "loading" card, or start reading it
    if (idx < 0 || idx >= file_count[s]) return NULL;
    int kind = preview_kind_of(files[s][idx].name);
    if (kind == PV_NONE) return NULL;
    wchar_t path[MAX_PATH * 2 + 2];
    panel_file_path(s, idx, path);
    Preview *pv = preview_find(path, files[s][idx].when);
    if (pv) { pv->stamp = ++preview_clock; return pv; }
    preview_ask(path);                                 // make sure it is being read
    preview_clear(&pv_placeholder);                    // and show the card right away, with the name
    pv_placeholder.used = 1;
    pv_placeholder.kind = kind;
    pv_placeholder.loading = 1;
    wcsncpy(pv_placeholder.path, path, MAX_PATH * 2 - 1);
    pv_placeholder.path[MAX_PATH * 2 - 1] = 0;
    return &pv_placeholder;
}

// where the card sits: to the right of the pointer, level with it, never under it and never off the window
void preview_place(int mx, int my) {
    int x = mx + PREVIEW_GAP;
    if (x + PREVIEW > W - 2) x = mx - PREVIEW_GAP - PREVIEW;      // no room on the right: flip to the left of the pointer
    if (x < 2) x = 2;
    int y = my - PREVIEW / 2;                                    // centred on the pointer's height...
    if (y < TOP + 2) y = TOP + 2;                                // ...then kept inside the window
    if (y + PREVIEW > H - 2) y = H - 2 - PREVIEW;
    pv_x = x; pv_y = y;
}
