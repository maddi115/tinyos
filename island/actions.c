// actions.c - what you can do to a file: open it, copy it, cut it, paste it,
//           delete it (to the Recycle Bin), or drop one onto the island.

#include "island.h"


void actions_open(int s, int idx) {
    wchar_t path[MAX_PATH * 2 + 2];
    panel_file_path(s, idx, path);
    ShellExecuteW(NULL, L"open", path, NULL, NULL, SW_SHOWNORMAL);   // the app Windows uses for this kind of file
}

// copy the files of a drop (or of the clipboard) into a folder: files only, never overwrite anything
static void actions_copy_drop(HDROP drop, int s, int *copied, int *skipped) {
    int n = DragQueryFileW(drop, 0xFFFFFFFF, NULL, 0);
    for (int i = 0; i < n; i++) {
        wchar_t src[MAX_PATH];
        if (!DragQueryFileW(drop, i, src, MAX_PATH)) continue;
        DWORD attr = GetFileAttributesW(src);
        if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) { (*skipped)++; continue; }   // files only
        const wchar_t *name = wcsrchr(src, L'\\');
        name = name ? name + 1 : src;
        wchar_t dst[MAX_PATH * 2 + 2];
        wcscpy(dst, folder[s]);
        wcscat(dst, L"\\");
        wcscat(dst, name);
        if (GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES) { (*skipped)++; continue; }   // never overwrite anything
        if (CopyFileW(src, dst, TRUE)) (*copied)++; else (*skipped)++;
    }
}

static void actions_say_copied(int s, int copied, int skipped) {
    wchar_t msg[128];
    if (copied) swprintf(msg, 128, L"copied %d file%s into %s", copied, copied == 1 ? L"" : L"s", section_name[s]);
    else        swprintf(msg, 128, L"nothing copied (%d skipped: already there, or a folder)", skipped);
    app_status(msg);
}

// files dropped from Explorer: copy them into the folder you dropped them on (the pill itself = Downloads)
void actions_files_dropped(HDROP drop) {
    POINT p;
    DragQueryPoint(drop, &p);
    ClientToScreen(win, &p);
    p.x -= win_x; p.y -= win_y;                               // now in canvas pixels, like everything else
    if (panel_hit_test(p.x, p.y).kind == HIT_NONE) {          // dropped beside the island, not on it: leave the files alone
        DragFinish(drop);
        app_status(L"drop files on the island to copy them");
        return;
    }
    int s = panel_section_at(p.y);                            // which folder's section? (the pill and the gaps count as Downloads)
    if (s < 0) s = 0;
    int copied = 0, skipped = 0;
    actions_copy_drop(drop, s, &copied, &skipped);
    DragFinish(drop);
    actions_say_copied(s, copied, skipped);
    panel_rescan();
}

void actions_open_first_selected(void) {
    for (int s = 0; s < SECTIONS; s++)
        for (int i = 0; i < file_count[s]; i++)
            if (sel[s][i]) { actions_open(s, i); return; }
}

// ---------- the clipboard: copy, cut, paste ----------
static size_t actions_selected_chars(void) {                    // how much room the selected paths need
    size_t chars = 1;
    for (int s = 0; s < SECTIONS; s++)
        for (int i = 0; i < file_count[s]; i++)
            if (sel[s][i]) chars += wcslen(folder[s]) + wcslen(files[s][i].name) + 2;
    return chars;
}
static wchar_t *actions_list_selected(wchar_t *out) {           // the selected paths, one after another, each ended by a zero
    for (int s = 0; s < SECTIONS; s++)
        for (int i = 0; i < file_count[s]; i++)
            if (sel[s][i]) {
                wcscpy(out, folder[s]); out += wcslen(out);
                *out++ = L'\\';
                wcscpy(out, files[s][i].name); out += wcslen(out);
                *out++ = 0;
            }
    *out = 0;
    return out;
}

// the picture itself on the clipboard, so it pastes into a chat window or an editor (we already hold the clipboard open)
static int actions_clipboard_add_image(const wchar_t *path) {
    GpBitmap *img = NULL;
    if (GdipCreateBitmapFromFile(path, &img) != Ok || !img) return 0;
    UINT w = 0, h = 0;
    GdipGetImageWidth((GpImage *)img, &w);
    GdipGetImageHeight((GpImage *)img, &h);
    if (w == 0 || h == 0 || w > 8192 || h > 8192) { GdipDisposeImage((GpImage *)img); return 0; }
    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = (LONG)w;
    bi.bmiHeader.biHeight = -(LONG)h;                     // top row first, like our own canvas
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    int ok = 0;
    if (bmp && bits) {
        HGDIOBJ old = SelectObject(dc, bmp);
        GpGraphics *g = NULL;
        if (GdipCreateFromHDC(dc, &g) == Ok) {
            GdipDrawImageRectI(g, (GpImage *)img, 0, 0, (INT)w, (INT)h);
            GdipDeleteGraphics(g);
            ok = 1;
        }
        SelectObject(dc, old);
    }
    if (ok) {                                            // the clipboard wants one block: a header, then the rows bottom-up
        DWORD head = sizeof(BITMAPINFOHEADER), row = (DWORD)w * 4;
        HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE, head + row * h);
        if (hmem) {
            BITMAPINFOHEADER *out = (BITMAPINFOHEADER *)GlobalLock(hmem);
            out->biSize = head; out->biWidth = (LONG)w; out->biHeight = (LONG)h;
            out->biPlanes = 1; out->biBitCount = 32; out->biCompression = BI_RGB;
            unsigned char *dst = (unsigned char *)out + head;
            for (UINT y = 0; y < h; y++)
                memcpy(dst + (size_t)(h - 1 - y) * row, (unsigned char *)bits + (size_t)y * row, row);
            GlobalUnlock(hmem);
            ok = SetClipboardData(CF_DIB, hmem) != NULL;
            if (!ok) GlobalFree(hmem);
        } else ok = 0;
    }
    if (bmp) DeleteObject(bmp);
    DeleteDC(dc);
    GdipDisposeImage((GpImage *)img);
    return ok;
}

int actions_clipboard_put(int cut) {                     // the selected files, in the format Explorer itself uses
    if (!sel_count) return 0;
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, sizeof(DROPFILES) + actions_selected_chars() * sizeof(wchar_t));
    if (!h) return 0;
    DROPFILES *df = (DROPFILES *)GlobalLock(h);
    df->pFiles = sizeof(DROPFILES);
    df->fWide = TRUE;
    actions_list_selected((wchar_t *)((char *)df + sizeof(DROPFILES)));
    GlobalUnlock(h);
    if (!OpenClipboard(win)) { GlobalFree(h); return 0; }
    EmptyClipboard();
    int ok = SetClipboardData(CF_HDROP, h) != NULL;     // from here on the clipboard owns the memory
    if (ok && cut) {                                    // tell Explorer these were cut, so it pastes them as a move
        HGLOBAL eff = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
        if (eff) {
            DWORD *d = (DWORD *)GlobalLock(eff);
            *d = DROPEFFECT_MOVE;
            GlobalUnlock(eff);
            SetClipboardData(RegisterClipboardFormatW(L"Preferred DropEffect"), eff);
        }
    }
    if (ok) {                                           // if a picture is selected, the picture goes on too
        int done = 0;
        for (int s = 0; s < SECTIONS && !done; s++)
            for (int i = 0; i < file_count[s] && !done; i++)
                if (sel[s][i] && preview_kind_of(files[s][i].name) == PV_IMAGE) {
                    wchar_t path[MAX_PATH * 2 + 2];
                    panel_file_path(s, i, path);
                    actions_clipboard_add_image(path);
                    done = 1;
                }
    }
    CloseClipboard();
    if (!ok) GlobalFree(h);
    return ok;
}

// a picture on the clipboard (a screenshot, say) becomes a .png in this folder
static const CLSID png_encoder = { 0x557cf406, 0x1a04, 0x11d3, { 0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e } };

// the screenshot button: the whole screen, saved into your Screenshots folder
int actions_take_screenshot(void) {
    if (!folder[1][0]) { app_status(L"no Screenshots folder to save into"); return 0; }
    ShowWindow(win, SW_HIDE);                            // so the island is not in its own picture
    int w = screen_w, h = screen_h, ok = 0;
    wchar_t path[MAX_PATH * 2 + 2] = L"";
    HDC screen = GetDC(NULL);
    HDC dc = CreateCompatibleDC(screen);
    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;                           // top row first
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (bmp && bits) {
        HGDIOBJ old = SelectObject(dc, bmp);
        BitBlt(dc, 0, 0, w, h, screen, 0, 0, SRCCOPY);
        SelectObject(dc, old);
        GpBitmap *img = NULL;                             // hand the pixels to Windows' picture engine
        if (GdipCreateBitmapFromScan0(w, h, w * 4, PixelFormat32bppRGB, (BYTE *)bits, &img) == Ok && img) {
            for (int n = 1; n <= 999 && !ok; n++) {       // never overwrite: the first free number
                swprintf(path, MAX_PATH * 2 + 2, L"%ls\\Screenshot (%d).png", folder[1], n);
                if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) continue;
                ok = GdipSaveImageToFile((GpImage *)img, path, &png_encoder, NULL) == Ok;
            }
            GdipDisposeImage((GpImage *)img);
        }
    }
    if (bmp) DeleteObject(bmp);
    DeleteDC(dc);
    ReleaseDC(NULL, screen);
    ShowWindow(win, SW_SHOWNOACTIVATE);                  // and it comes straight back
    if (!ok) { app_status(L"could not take the screenshot"); return 0; }
    wchar_t *name = wcsrchr(path, L'\\');
    wchar_t msg[160];
    swprintf(msg, 160, L"saved %ls into Screenshots", name ? name + 1 : path);
    app_status(msg);
    panel_rescan();
    return 1;
}

static int actions_clipboard_paste_image(int s, wchar_t *saved) {     // the clipboard must already be open
    HGLOBAL hmem = (HGLOBAL)GetClipboardData(CF_DIB);
    if (!hmem) return 0;
    BITMAPINFOHEADER *bi = (BITMAPINFOHEADER *)GlobalLock(hmem);
    if (!bi) return 0;
    int w = bi->biWidth, h = bi->biHeight < 0 ? -bi->biHeight : bi->biHeight, ok = 0;
    if (w > 0 && h > 0 && w <= 8192 && h <= 8192) {
        int palette = bi->biClrUsed ? (int)bi->biClrUsed : (bi->biBitCount <= 8 ? (1 << bi->biBitCount) : 0);
        GpBitmap *img = NULL;
        if (GdipCreateBitmapFromGdiDib((BITMAPINFO *)bi, (BYTE *)bi + bi->biSize + palette * 4, &img) == Ok && img) {
            for (int n = 1; n <= 100 && !ok; n++) {            // never overwrite: first free name
                swprintf(saved, MAX_PATH * 2 + 2, n == 1 ? L"%ls\\pasted.png" : L"%ls\\pasted-%d.png", folder[s], n);
                if (GetFileAttributesW(saved) != INVALID_FILE_ATTRIBUTES) continue;
                ok = GdipSaveImageToFile((GpImage *)img, saved, &png_encoder, NULL) == Ok;
            }
            GdipDisposeImage((GpImage *)img);
        }
    }
    GlobalUnlock(hmem);
    return ok;
}

int actions_clipboard_paste(int s) {                     // clipboard files (or a picture) into this section's folder
    if (!OpenClipboard(win)) return 0;
    HDROP drop = (HDROP)GetClipboardData(CF_HDROP);
    int copied = 0, skipped = 0;
    wchar_t saved[MAX_PATH * 2 + 2] = L"";
    if (drop) actions_copy_drop(drop, s, &copied, &skipped);
    else if (actions_clipboard_paste_image(s, saved)) {          // no files, but there is a picture: keep it as a .png
        CloseClipboard();
        wchar_t *name = wcsrchr(saved, L'\\');
        wchar_t msg[160];
        swprintf(msg, 160, L"saved %ls into %ls", name ? name + 1 : saved, section_name[s]);
        app_status(msg);
        panel_rescan();
        return 1;
    }
    CloseClipboard();
    actions_say_copied(s, copied, skipped);
    if (copied) panel_rescan();
    return copied;
}

int actions_clipboard_has(void) {                 // asked once, when the menu opens
    if (!OpenClipboard(win)) return 1;                      // cannot tell: leave it enabled
    int has = GetClipboardData(CF_HDROP) != NULL || GetClipboardData(CF_DIB) != NULL;
    CloseClipboard();
    return has;
}

// ---------- delete: to the Recycle Bin, so a mistake can be undone ----------
int actions_delete_selected(void) {
    if (!sel_count) return 0;
    HGLOBAL h = GlobalAlloc(GHND, actions_selected_chars() * sizeof(wchar_t));
    if (!h) return 0;
    wchar_t *list = (wchar_t *)GlobalLock(h);
    actions_list_selected(list);
    SHFILEOPSTRUCTW op = { 0 };
    op.hwnd = win;
    op.wFunc = FO_DELETE;
    op.pFrom = list;                                    // a list of paths ended by two zeros
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;   // FOF_ALLOWUNDO = the Recycle Bin
    int gone = sel_count, rc = SHFileOperationW(&op);
    GlobalUnlock(h);
    GlobalFree(h);
    if (rc != 0) { app_status(L"could not delete (something is using the file)"); return 0; }
    wchar_t msg[128];
    swprintf(msg, 128, L"moved %d file%s to the Recycle Bin", gone, gone == 1 ? L"" : L"s");
    app_status(msg);
    panel_select_clear();
    panel_rescan();
    return gone;
}
