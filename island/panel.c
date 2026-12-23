// panel.c - the file panel: your three folders, the paging, the selection,
//           where every row sits on screen, and the words (sizes, ages).

#include "island.h"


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
static SelKeep sel_keep[KEEP];
static int sel_keep_n = 0;

static void panel_select_snapshot(void) {
    sel_keep_n = 0;
    for (int s = 0; s < SECTIONS; s++)
        for (int i = 0; i < file_count[s]; i++)
            if (sel[s][i] && sel_keep_n < KEEP) {
                sel_keep[sel_keep_n].s = s;
                wcsncpy(sel_keep[sel_keep_n].name, files[s][i].name, MAX_PATH - 1);
                sel_keep[sel_keep_n].name[MAX_PATH - 1] = 0;
                sel_keep[sel_keep_n].when = files[s][i].when;
                sel_keep_n++;
            }
}
static void panel_select_restore(void) {
    panel_select_clear();
    for (int k = 0; k < sel_keep_n; k++) {
        int s = sel_keep[k].s;
        for (int i = 0; i < file_count[s]; i++)
            if (CompareFileTime(&files[s][i].when, &sel_keep[k].when) == 0 && wcscmp(files[s][i].name, sel_keep[k].name) == 0) {
                panel_select_set(s, i, 1);
                break;
            }
    }
}

// Ask Windows where a folder really is (it follows you if you moved it).
// If Windows can't tell us, guess from %USERPROFILE%.
void panel_find_folder(int s, const KNOWNFOLDERID *id, const wchar_t *under_home) {
    folder[s][0] = 0;
    PWSTR p = NULL;
    if (SHGetKnownFolderPath(id, 0, NULL, &p) == S_OK && p) {
        wcsncpy(folder[s], p, MAX_PATH - 1);
        folder[s][MAX_PATH - 1] = 0;
        CoTaskMemFree(p);
        return;
    }
    wchar_t home[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    if (wcslen(home) + wcslen(under_home) >= MAX_PATH) return;
    wcscpy(folder[s], home);
    wcscat(folder[s], under_home);
}

// remember a file in its folder's list, newest first (only the newest KEEP are kept)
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

// read one folder: files only, no hidden ones, newest first
static void panel_scan_folder(int s) {
    file_count[s] = 0;
    folder_ok[s] = 0;
    if (!folder[s][0]) return;
    wchar_t pattern[MAX_PATH + 4];
    wcscpy(pattern, folder[s]);
    wcscat(pattern, L"\\*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;                 // no such folder (yet)
    folder_ok[s] = 1;
    do {
        if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN)) continue;
        unsigned long long size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        panel_add_entry(s, fd.cFileName, size, fd.ftLastWriteTime);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    int pages = panel_page_count(s);
    if (page[s] >= pages) page[s] = pages > 0 ? pages - 1 : 0;
}

static void panel_scan_all(void) { for (int s = 0; s < SECTIONS; s++) panel_scan_folder(s); }
void panel_rescan(void) { panel_select_snapshot(); panel_scan_all(); panel_select_restore(); app_content_changed(); }   // read the folders, keep what was selected

// ---------- where things are on screen (all of it follows the springy sizes) ----------
float panel_full_h(void)    { return 8 + SECTIONS * (HEAD_H + rows_per_page * ROW_H) + FOOT_H + 6; }
float panel_top(void)       { return TOP + pill_h + 6; }                                   // the panel hangs under the pill
float panel_section_top(int s)    { return panel_top() + 8 + s * (HEAD_H + rows_per_page * ROW_H); }

void panel_turn_page(int s, int delta) {
    int pages = panel_page_count(s);
    if (pages < 1) return;
    page[s] += delta;
    if (page[s] < 0) page[s] = 0;
    if (page[s] >= pages) page[s] = pages - 1;
    app_content_changed();
}

float panel_shot_x(void) {                      // right of the picture, inside the pill
    float zone = pill_h < 46 ? pill_h : 46;
    return W / 2.0f - pill_w / 2 + zone + 2;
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

// which folder's section is this point in? (-1 = not in any)
int panel_section_at(int my) {
    for (int s = 0; s < SECTIONS; s++) {
        float y0 = panel_section_top(s);
        if (my >= y0 && my < y0 + HEAD_H + rows_per_page * ROW_H) return s;
    }
    return -1;
}

void panel_file_path(int s, int idx, wchar_t *out) {       // out must hold MAX_PATH * 2 + 2
    wcscpy(out, folder[s]);
    wcscat(out, L"\\");
    wcscat(out, files[s][idx].name);
}

// ---------- small words for the panel: sizes and ages ----------
void panel_fmt_size(wchar_t *out, size_t n, unsigned long long bytes) {
    if (bytes < 1024ull)                 swprintf(out, n, L"%llu B", bytes);
    else if (bytes < 1024ull * 1024)     swprintf(out, n, L"%.1f KB", bytes / 1024.0);
    else if (bytes < 1024ull * 1024 * 1024) swprintf(out, n, L"%.1f MB", bytes / (1024.0 * 1024));
    else                                 swprintf(out, n, L"%.2f GB", bytes / (1024.0 * 1024 * 1024));
}

// "just now", "5m ago", "3h ago", "2d ago", then a plain date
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
