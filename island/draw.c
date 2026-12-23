// draw.c - every pixel: the rounded box, the panel text, the preview card
//           and the menu. Nothing else in the program paints.

#include "island.h"

static int drawn_rows = 0;                // canvas rows painted last frame (everything below is already clear)
static int prev_bx0 = 0, prev_bx1 = 0;     // the columns the box covered last frame (so its leftovers get wiped)

// ---------- the colors: shadcn/ui's dark theme (zinc) ----------
static const float C_BG[3]     = { 0, 0, 0 };         // background        #000000  (true black)
static const float C_CARD[3]   = { 10, 10, 10 };      // card              #0a0a0a
static const float C_BORDER[3] = { 38, 38, 38 };      // border            #262626
static const float C_SEP[3]    = { 28, 28, 28 };      // separator         #1c1c1c
static const float C_FG[3]     = { 237, 237, 237 };   // foreground        #ededed
static const float C_MUTED[3]  = { 161, 161, 161 };   // muted-foreground  #a1a1a1
static const float C_ACCENT[3] = { 28, 28, 28 };      // accent (hover)    #1c1c1c
static const float C_SELECT[3] = { 38, 38, 38 };      // a selected row    #262626
static const float C_SECOND[3] = { 23, 23, 23 };      // secondary (badge) #171717
static const float C_FOOT[3]   = { 122, 122, 122 };   // a quieter grey for the footer #7a7a7a
static const float C_CARD_EDGE[3] = { 48, 48, 48 };   // the preview card's border        #303030

static void draw_wipe_rect(int x, int y, int w, int h);

// v3: the debug numbers (F3). They sit in the empty corner of the canvas,
// so they never touch the island's own look.
#define HUD_X 8
#define HUD_Y 6
#define HUD_W 300
#define HUD_H 20
static int hud_drawn = 0;
static void hud_draw(void) {
    draw_wipe_rect(HUD_X, HUD_Y, HUD_W, HUD_H);
    if (!hud_on) return;
    wchar_t buf[256];
    swprintf(buf, 256, L"%d fps  draw %.1f  up %.1f ms  %d KB  skip %d", hud_fps, frame_ms, upload_ms, upload_kb, skipped_frames);
    SelectObject(canvas, font_foot);
    SetTextColor(canvas, GDI(C_MUTED));
    RECT box = { HUD_X + 4, HUD_Y, HUD_X + HUD_W, HUD_Y + HUD_H };
    DrawTextW(canvas, buf, -1, &box, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();
    for (int y = HUD_Y; y < HUD_Y + HUD_H; y++)                  // Windows' text has no alpha: give it a solid black box
        for (int x = HUD_X; x < HUD_X + HUD_W; x++) px[y * W + x] |= 0xFF000000u;
}

// ---------- v3.1: the panel's words live in a layer of their own ----------
// Windows used to write ~120 pieces of text on every frame. Now they are written once
// into this second canvas, and copied from there until something in them changes.
static HDC text_dc;
static unsigned *text_px;
void draw_init(void) {
    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    text_dc = CreateCompatibleDC(NULL);
    SelectObject(text_dc, CreateDIBSection(text_dc, &bi, DIB_RGB_COLORS, (void **)&text_px, NULL, 0));
    SetBkMode(text_dc, TRANSPARENT);
}

// ---------- v3.1: everything that decides how a frame looks ----------
// If all of this is the same as last time, the picture would be the same too, so it is not drawn.
// Anything new that shows on screen has to be in here, or call app_content_changed().
typedef struct {
    float pill_w, pill_h, panel_h, panel_fade, text_fade, preview_fade, bright;
    int pulse, hover_kind, hover_s, hover_row, menu_x, menu_y, menu_hover, card_x, card_y;
    int card_loading, drag, status_on, hud, stats;
    const void *card;
    unsigned rev;
} Look;
static Look look_drawn;

static void look_now(Look *k) {
    memset(k, 0, sizeof *k);                                     // (the gaps too: it is compared as bytes)
    Hit h = panel_hit_test(mouse_x, mouse_y);
    k->pill_w = pill_w; k->pill_h = pill_h; k->panel_h = panel_h;
    k->panel_fade = panel_fade; k->text_fade = text_fade; k->preview_fade = preview_fade; k->bright = island_bright;
    k->pulse = (int)floorf(sinf(pulse_t_ * 3.0f) * 8.0f + 0.5f);  // the pulse moves ~1 pixel: 1/8 steps are plenty
    if (h.kind == HIT_FILE) { k->hover_kind = h.kind; k->hover_s = h.section; k->hover_row = h.row; }
    if (menu_open) { k->menu_x = menu_x + 1; k->menu_y = menu_y + 1; k->menu_hover = menu_hover; }
    if (preview_fade > 0.01f && pv_cur) { k->card = pv_cur; k->card_x = pv_x; k->card_y = pv_y; k->card_loading = pv_cur->loading; }
    k->drag = drag_active; k->status_on = clock_t_ < status_until; k->hud = hud_on;
    k->rev = content_rev;
    if (panel_fade > 0) k->stats = stats_rev;
}
int draw_needed(void) {
    Look k;
    look_now(&k);
    return memcmp(&k, &look_drawn, sizeof k) != 0;
}

// the count badge under each folder name: where it sits (measured while the text is drawn)
static float badge_x0[SECTIONS], badge_x1[SECTIONS], badge_y0[SECTIONS], badge_y1[SECTIONS];
static int menu_drawn = 0, menu_drawn_x = 0, menu_drawn_y = 0;
static const wchar_t *const menu_name[MENU_ITEMS] = { L"Open", L"Copy", L"Cut", L"Paste", L"Delete", L"Select all", L"Quit" };
static int pv_drawn = 0, pv_drawn_x = 0, pv_drawn_y = 0;   // where it sat last frame (so we can wipe it)

// the right-click menu: Windows writes the words, the pixel pass paints the card around them
static void draw_menu_text(void) {
    if (!menu_open) return;
    SelectObject(canvas, font_row);
    for (int i = 0; i < MENU_ITEMS; i++) {
        SetTextColor(canvas, GDI(menu_item_enabled(i) ? C_FG : C_FOOT));     // greyed out when it cannot be done
        RECT box = { menu_x + 14, menu_y + MENU_PAD + i * MENU_ROW, menu_x + MENU_W - 10, menu_y + MENU_PAD + (i + 1) * MENU_ROW };
        DrawTextW(canvas, menu_name[i], -1, &box, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
}

static void draw_menu_card(void) {
    if (!menu_open) return;
    const float R = 8.0f;
    float ccx = menu_x + MENU_W / 2.0f, ccy = menu_y + MENU_H / 2.0f;
    for (int y = menu_y - 2; y < menu_y + MENU_H + 3; y++) {
        if (y < 0 || y >= H) continue;
        float fy = y + 0.5f;
        int row = (int)((fy - menu_y - MENU_PAD) / MENU_ROW);
        if (row < 0 || row >= MENU_ITEMS) row = -1;
        for (int x = menu_x - 2; x < menu_x + MENU_W + 3; x++) {
            if (x < 0 || x >= W) continue;
            unsigned *p = &px[y * W + x];
            float fx = x + 0.5f;
            float qx = fabsf(fx - ccx) - (MENU_W / 2.0f - R), qy = fabsf(fy - ccy) - (MENU_H / 2.0f - R);
            float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
            float d = (ox > 0 && oy > 0 ? sqrtf(ox * ox + oy * oy) : ox + oy) + (in < 0 ? in : 0) - R;
            float inside = app_clampf(0.5f - d, 0, 1);
            if (inside <= 0) { *p = 0; continue; }
            const float *bg = d > -1.0f ? C_BORDER : C_CARD;                  // a hairline around the menu
            if (row >= 0 && row == menu_hover && fx >= menu_x + 4 && fx < menu_x + MENU_W - 4) bg = C_ACCENT;
            if (row == MI_QUIT && fy - (menu_y + MENU_PAD + row * MENU_ROW) < 1.0f
                && fx >= menu_x + 8 && fx < menu_x + MENU_W - 8) bg = C_SEP;   // a hairline above Quit
            float tr = ((*p >> 16) & 255) / 255.0f, tg = ((*p >> 8) & 255) / 255.0f, tb = (*p & 255) / 255.0f;
            float cov = tr > tg ? (tr > tb ? tr : tb) : (tg > tb ? tg : tb);
            float cr = bg[0] * (1 - cov) + tr * 255, cg = bg[1] * (1 - cov) + tg * 255, cb = bg[2] * (1 - cov) + tb * 255;
            float a = inside * island_bright;
            *p = ((unsigned)(a * 255) << 24) | ((unsigned)(cr * a) << 16) | ((unsigned)(cg * a) << 8) | (unsigned)(cb * a);
        }
    }
}

static void draw_wipe_rect(int x, int y, int w, int h) {             // make a piece of the canvas see-through again
    for (int yy = y; yy < y + h; yy++) {
        if (yy < 0 || yy >= H) continue;
        int x0 = x < 0 ? 0 : x, x1 = x + w > W ? W : x + w;
        if (x1 > x0) memset(&px[yy * W + x0], 0, (size_t)(x1 - x0) * 4);
    }
}

// the file's name out of its full path (for the card while it is loading)
static const wchar_t *draw_basename(const wchar_t *path) {
    const wchar_t *p = path, *last = path;
    for (; *p; p++) if (*p == L'\\' || *p == L'/') last = p + 1;
    return last;
}

// paint the card: a rounded square with a hairline border, the picture or the text inside
static void draw_preview_card(void) {
    if (preview_fade <= 0.01f || !pv_cur) return;
    const float R = 8.0f, fade = preview_fade;
    float ccx = pv_x + PREVIEW / 2.0f, ccy = pv_y + PREVIEW / 2.0f;
    int ix0 = pv_x + (PREVIEW - pv_cur->w) / 2, iy0 = pv_y + (PREVIEW - pv_cur->h) / 2;   // the picture, centered
    for (int y = pv_y - 2; y < pv_y + PREVIEW + 3; y++) {
        if (y < 0 || y >= H) continue;
        float fy = y + 0.5f;
        float line_fade = 1.0f;                                  // the bottom of a text preview fades away
        if (pv_cur->kind == PV_TEXT) line_fade = 1.0f - app_clampf((fy - (pv_y + PREVIEW - 56.0f)) / 56.0f, 0, 1);
        for (int x = pv_x - 2; x < pv_x + PREVIEW + 3; x++) {
            if (x < 0 || x >= W) continue;
            unsigned *p = &px[y * W + x];
            float fx = x + 0.5f;
            float qx = fabsf(fx - ccx) - (PREVIEW / 2.0f - R), qy = fabsf(fy - ccy) - (PREVIEW / 2.0f - R);
            float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
            float d = (ox > 0 && oy > 0 ? sqrtf(ox * ox + oy * oy) : ox + oy) + (in < 0 ? in : 0) - R;
            float inside = app_clampf(0.5f - d, 0, 1);
            if (inside <= 0) { *p = 0; continue; }
            const float *bg = d > -1.0f ? C_CARD_EDGE : C_CARD;   // a hairline border around the card
            float cr = bg[0], cg = bg[1], cb = bg[2];
            if (pv_cur->kind == PV_TEXT || pv_cur->loading || pv_cur->failed) {   // text Windows already wrote into the canvas
                float tr = ((*p >> 16) & 255) / 255.0f, tg = ((*p >> 8) & 255) / 255.0f, tb = (*p & 255) / 255.0f;
                float cov = (tr > tg ? (tr > tb ? tr : tb) : (tg > tb ? tg : tb)) * line_fade;
                cr = cr * (1 - cov) + C_FG[0] * cov; cg = cg * (1 - cov) + C_FG[1] * cov; cb = cb * (1 - cov) + C_FG[2] * cov;
            } else {
                int ix = x - ix0, iy = y - iy0;
                if (ix >= 0 && iy >= 0 && ix < pv_cur->w && iy < pv_cur->h) {
                    const unsigned char *s = &pv_cur->img[(iy * PREVIEW + ix) * 4];
                    float a = s[0] / 255.0f, r = s[1], g = s[2], b = s[3];
                    if (!pv_cur->premul) { r *= a; g *= a; b *= a; }
                    cr = cr * (1 - a) + r; cg = cg * (1 - a) + g; cb = cb * (1 - a) + b;   // the picture over the card
                }
            }
            float a = inside * fade * island_bright;
            *p = ((unsigned)(a * 255) << 24) | ((unsigned)(cr * a) << 16) | ((unsigned)(cg * a) << 8) | (unsigned)(cb * a);
        }
    }
}

// the panel's words: folder names, page arrows, file rows, and the footer
static void draw_panel_text(float left, float right) {
    HDC canvas = text_dc;                                    // the words go into their own layer
    wchar_t tmp[64];
    RECT box;
    for (int s = 0; s < SECTIONS; s++) {
        float y0 = panel_section_top(s);

        SelectObject(canvas, font_head);
        SetTextColor(canvas, GDI(C_FG));
        box = (RECT){ (LONG)(left + 16), (LONG)y0, (LONG)(right - 120), (LONG)(y0 + HEAD_H) };
        DrawTextW(canvas, section_name[s], -1, &box, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

        // the count badge beside the folder name (its background is painted in the pixel pass)
        wchar_t cnt[16];
        swprintf(cnt, 16, L"%d", file_count[s]);
        SIZE nsz, bsz;
        GetTextExtentPoint32W(canvas, section_name[s], (int)wcslen(section_name[s]), &nsz);
        SelectObject(canvas, font_badge);
        GetTextExtentPoint32W(canvas, cnt, (int)wcslen(cnt), &bsz);
        badge_x0[s] = left + 16 + nsz.cx + 8;
        badge_x1[s] = badge_x0[s] + bsz.cx + 12;
        badge_y0[s] = y0 + (HEAD_H - 16) / 2.0f;
        badge_y1[s] = badge_y0[s] + 16;
        SetTextColor(canvas, GDI(C_MUTED));
        box = (RECT){ (LONG)badge_x0[s], (LONG)badge_y0[s], (LONG)badge_x1[s], (LONG)badge_y1[s] };
        DrawTextW(canvas, cnt, -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        if (!folder_ok[s]) {                                           // Windows can't find this folder
            SelectObject(canvas, font_row);
            SetTextColor(canvas, GDI(C_MUTED));
            box = (RECT){ (LONG)(badge_x1[s] + 10), (LONG)y0, (LONG)(right - 120), (LONG)(y0 + HEAD_H) };
            DrawTextW(canvas, L"(no folder)", -1, &box, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }

        int pages = panel_page_count(s);                                     // "< 1/5 >" when there is more than one page
        if (pages > 1) {
            SelectObject(canvas, font_row);
            SetTextColor(canvas, GDI(C_MUTED));
            swprintf(tmp, 64, L"%d/%d", page[s] + 1, pages);
            box = (RECT){ (LONG)(right - 76), (LONG)y0, (LONG)(right - 36), (LONG)(y0 + HEAD_H) };
            DrawTextW(canvas, tmp, -1, &box, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            box = (RECT){ (LONG)(right - 98), (LONG)y0, (LONG)(right - 76), (LONG)(y0 + HEAD_H) };
            DrawTextW(canvas, L"<", -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            box = (RECT){ (LONG)(right - 30), (LONG)y0, (LONG)(right - 8), (LONG)(y0 + HEAD_H) };
            DrawTextW(canvas, L">", -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }

        SelectObject(canvas, font_row);
        for (int r = 0; r < rows_per_page; r++) {                      // this page's files: name, age, size
            int idx = page[s] * rows_per_page + r;
            if (idx >= file_count[s]) break;
            float ry = y0 + HEAD_H + r * ROW_H;
            SetTextColor(canvas, GDI(C_FG));
            box = (RECT){ (LONG)(left + 16), (LONG)ry, (LONG)(right - 190), (LONG)(ry + ROW_H) };
            DrawTextW(canvas, files[s][idx].name, -1, &box, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            SetTextColor(canvas, GDI(C_MUTED));
            panel_fmt_age(tmp, 64, files[s][idx].when);
            box = (RECT){ (LONG)(right - 180), (LONG)ry, (LONG)(right - 84), (LONG)(ry + ROW_H) };
            DrawTextW(canvas, tmp, -1, &box, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            panel_fmt_size(tmp, 64, files[s][idx].size);
            box = (RECT){ (LONG)(right - 78), (LONG)ry, (LONG)(right - 16), (LONG)(ry + ROW_H) };
            DrawTextW(canvas, tmp, -1, &box, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    }

    float fy = panel_top() + panel_full_h() - FOOT_H - 4;              // the footer: what just happened, or what this panel does
    SelectObject(canvas, font_foot);
    SetTextColor(canvas, GDI(C_FOOT));
    box = (RECT){ (LONG)(left + 16), (LONG)fy, (LONG)(right - 16), (LONG)(fy + FOOT_H) };
    wchar_t hint[200];
    if (drag_active) swprintf(hint, 200, L"dragging %ls", drag_name);
    else if (sel_count) swprintf(hint, 200, L"%d selected   Ctrl+C copy   Ctrl+X cut   Ctrl+V paste   Del", sel_count);
    else          swprintf(hint, 200, L"v" ISLAND_VERSION L"   click = select   double-click = open   right-click = menu");
    const wchar_t *foot = drag_active ? hint : (clock_t_ < status_until ? status : hint);
    DrawTextW(canvas, foot, -1, &box, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

// The words are written once, for a panel that is fully open, and then only slid into place.
// So while the panel grows, the text is uncovered instead of being written again every frame.
#define TEXT_PILL_H 36.0f
static void draw_panel_layer(int slide, int x0, int x1, int y1) {
    typedef struct { unsigned rev; int drag, status_on; } Key;
    static Key was;
    static int have = 0;
    Key now;
    memset(&now, 0, sizeof now);
    now.rev = content_rev; now.drag = drag_active; now.status_on = clock_t_ < status_until;
    if (!have || memcmp(&now, &was, sizeof now) != 0) {
        memset(text_px, 0, (size_t)W * H * 4);
        float h = pill_h;
        pill_h = TEXT_PILL_H;                                    // the text code asks where things are: say "open, at rest"
        draw_panel_text(W / 2.0f - PANEL_W / 2.0f, W / 2.0f + PANEL_W / 2.0f);
        pill_h = h;
        GdiFlush();
        was = now; have = 1;
    }
    for (int y = (int)panel_top(); y < y1; y++) {
        int from = y - slide;
        if (from >= 0 && from < H) memcpy(&px[y * W + x0], &text_px[from * W + x0], (size_t)(x1 - x0) * 4);
    }
}

void draw_frame(void) {
    // Usually the only thing moving is the little pulse. Then only the pill's own rows are drawn
    // and handed over, not the whole panel under it.
    Look before = look_drawn;
    look_now(&look_drawn);                                            // what this frame shows
    before.pulse = look_drawn.pulse;
    before.stats = look_drawn.stats;                                  // (the numbers are in the pill too)
    int pulse_only = frame_count > 0 && !hud_on && !hud_drawn && !menu_open && !look_drawn.card && !pv_drawn && !menu_drawn
                     && memcmp(&before, &look_drawn, sizeof before) == 0;
    float pulse = look_drawn.pulse / 8.0f;
    float cx = W / 2.0f;
    float box_h = pill_h + (panel_h > 0.5f ? panel_h + 6 : 0);        // pill + panel = one rounded box
    float cy = TOP + box_h / 2, pill_cy = TOP + pill_h / 2;           // the middle of the box, and of the pill part
    float left = cx - pill_w / 2, right = cx + pill_w / 2;
    float pill_corner = box_h / 2 < 24 ? box_h / 2 : 24;             // just the pill: fully round
    float corner = pill_corner + (8.0f - pill_corner) * app_clampf(panel_h / 60.0f, 0, 1);   // with the panel open: a card (8px)
    float zone = pill_h < 46 ? pill_h : 46;                           // the space on the left for the picture
    float shot_x = panel_shot_x();                                    // the screenshot button, right of the picture
    float ptop = panel_top();
    int y1 = (int)(TOP + box_h + 3);                                  // nothing shows below this row
    if (y1 > H) y1 = H;
    int box_y1 = y1;                                                  // how tall the picture is
    if (pulse_only && y1 > (int)ptop) y1 = (int)ptop;                 // how much of it is drawn this time

    // 1) wipe last frame, then let Windows' own font engine write the text straight into our pixels
    int dirty = y1;
    if (dirty > H) dirty = H;
    int clear_to = drawn_rows > dirty ? drawn_rows : dirty;
    if (clear_to > H) clear_to = H;
    if (pulse_only) clear_to = y1;
    int bx0 = (int)(left - 24), bx1 = (int)(right + 24);            // the columns the box covers this frame, with room for stray text
    if (bx0 < 0) bx0 = 0;
    if (bx1 > W) bx1 = W;
    int wx0 = bx0 < prev_bx0 ? bx0 : prev_bx0;                      // ...and the ones it covered last frame:
    int wx1 = bx1 > prev_bx1 ? bx1 : prev_bx1;                      // the box animates, so both have to go
    for (int y = 0; y < clear_to; y++) memset(&px[y * W + wx0], 0, (size_t)(wx1 - wx0) * 4);
    prev_bx0 = bx0; prev_bx1 = bx1;
    if (!pulse_only) drawn_rows = dirty;
    if (pv_drawn) draw_wipe_rect(pv_drawn_x - 2, pv_drawn_y - 2, PREVIEW + 5, PREVIEW + 5);            // last frame's card
    if (preview_fade > 0.01f && pv_cur) draw_wipe_rect(pv_x - 2, pv_y - 2, PREVIEW + 5, PREVIEW + 5);   // this frame's card
    if (menu_drawn) draw_wipe_rect(menu_drawn_x - 2, menu_drawn_y - 2, MENU_W + 5, MENU_H + 5);        // last frame's menu
    if (menu_open) draw_wipe_rect(menu_x - 2, menu_y - 2, MENU_W + 5, MENU_H + 5);                     // this frame's menu

    SetBkMode(canvas, TRANSPARENT);
    if (text_fade > 0.01f && line_count > 0) {
        SetTextColor(canvas, GDI(C_FG));
        if (line_count == 1) {
            SelectObject(canvas, font);
            RECT box = { (LONG)(shot_x + SHOT_W + 8), (LONG)(pill_cy - 20), (LONG)(right - zone * 0.5f), (LONG)(pill_cy + 20) };
            DrawTextW(canvas, lines[0], -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        } else {                                                        // ASCII art: typewriter font, lined up left
            SelectObject(canvas, mono);
            float y0 = pill_cy - line_count * line_h / 2.0f;
            for (int i = 0; i < line_count; i++) {
                RECT box = { (LONG)(shot_x + SHOT_W + 8), (LONG)(y0 + i * line_h), (LONG)(right - 12), (LONG)(y0 + (i + 1) * line_h) };
                DrawTextW(canvas, lines[i], -1, &box, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
            }
        }
    }
    int slide = (int)floorf(pill_h - TEXT_PILL_H + 0.5f);               // how far the words are from where they were written
    if (panel_fade > 0.01f && !pulse_only) { GdiFlush(); draw_panel_layer(slide, bx0, bx1, y1); }
    // the CPU and memory numbers, on the right of the pill (a message has priority)
    int show_stats = panel_fade > 0.01f && text_fade <= 0.01f && pill_w > PANEL_W - 24;
    if (show_stats) {
        SelectObject(canvas, font_foot);
        SetTextColor(canvas, GDI(C_MUTED));
        RECT box = { (LONG)(shot_x + SHOT_W + 8), (LONG)(pill_cy - 10), W / 2 + PANEL_W / 2 - 16, (LONG)(pill_cy + 10) };
        DrawTextW(canvas, stats_text, -1, &box, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    float pill_fade = show_stats ? panel_fade : text_fade;
    GdiFlush();

    // the file row under the mouse is drawn a little lighter
    Hit hover = panel_hit_test(mouse_x, mouse_y);
    float hl_top = 0, hl_bot = -1;
    if (hover.kind == HIT_FILE) {
        hl_top = panel_section_top(hover.section) + HEAD_H + (hover.row - page[hover.section] * rows_per_page) * ROW_H;
        hl_bot = hl_top + ROW_H;
    }

    // the pulsing dot on the left: green = connected to maddis-os, grey = waiting
    float dot_x = left + zone / 2, dot_r = 5.0f + 1.2f * pulse;
    float icon_size = zone * 0.66f * (1.0f + 0.04f * pulse);     // your picture, gently pulsing
    float icon_left = dot_x - icon_size / 2, icon_top = pill_cy - icon_size / 2;
    float icon_strength = connected ? 1.0f : 0.35f;                               // faded while waiting
    float dot_R = connected ? 48 : 120, dot_G = connected ? 209 : 120, dot_B = connected ? 88 : 120;

    // 2) every pixel of the box (smooth edges, no jaggies). Only the box's own columns and rows are touched.
    int x0 = bx0, x1 = bx1;
    unsigned plain_px = (unsigned)(island_bright * 255) << 24;       // C_BG is pure black: only its alpha counts
    for (int y = 0; y < y1; y++) {
        float fy = y + 0.5f;
        int in_panel = fy >= ptop;                                      // below the pill part: the file panel
        int on_row = in_panel && fy >= hl_top && fy < hl_bot;           // the file row under the mouse
        int sep = 0, badge = -1;                                        // a hairline under a header, or a count badge
        int row_s = -1, row_idx = -1;                                   // the file row at this height, if there is one
        if (in_panel)
            for (int s = 0; s < SECTIONS; s++) {
                float sy = panel_section_top(s);
                if (fy >= sy + HEAD_H - 1.0f && fy < sy + HEAD_H) sep = 1;
                if (fy >= badge_y0[s] + slide && fy < badge_y1[s] + slide) badge = s;
                if (fy >= sy + HEAD_H && fy < sy + HEAD_H + rows_per_page * ROW_H) {
                    int idx = page[s] * rows_per_page + (int)((fy - sy - HEAD_H) / ROW_H);
                    if (idx < file_count[s]) { row_s = s; row_idx = idx; }
                }
            }
        // Most of the panel is plain background. Those pixels need no maths at all.
        int plain = in_panel && !sep && badge < 0 && !on_row && fabsf(fy - cy) < box_h / 2 - corner - 1
                    && !(row_s >= 0 && panel_is_selected(row_s, row_idx));
        int plain0 = plain ? (int)left + 3 : x1, plain1 = (int)right - 3;
        for (int x = x0; x < x1; x++) {
            unsigned *p = &px[y * W + x];
            if (x >= plain0 && x < plain1 && !(*p & 0xFFFFFFu)) { *p = plain_px; continue; }
            float fx = x + 0.5f;
            // distance to the edge of a rounded box (a pill when it's small)
            float qx = fabsf(fx - cx) - (pill_w / 2 - corner), qy = fabsf(fy - cy) - (box_h / 2 - corner);
            float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
            float d = (ox > 0 && oy > 0 ? sqrtf(ox * ox + oy * oy) : ox + oy) + (in < 0 ? in : 0) - corner;
            float inside = app_clampf(0.5f - d, 0, 1);                      // 1 = inside, 0 = outside
            if (inside <= 0) { *p = 0; continue; }

            float fade = in_panel ? panel_fade : pill_fade;
            float tr = ((*p >> 16) & 255) / 255.0f * fade;              // the text Windows wrote here, in its own color
            float tg = ((*p >> 8) & 255) / 255.0f * fade;
            float tb = (*p & 255) / 255.0f * fade;
            float cov = tr > tg ? (tr > tb ? tr : tb) : (tg > tb ? tg : tb);   // how much of this pixel is text
            const float *bg = C_BG;                                     // the box is the theme's background...
            if (!in_panel) {                                            // the screenshot button: a small camera
                float sy = pill_cy - SHOT_H / 2.0f;
                if (fx >= shot_x && fx < shot_x + SHOT_W && fy >= sy && fy < sy + SHOT_H) {
                    float bx = (fx - shot_x) / SHOT_W - 0.5f, by = (fy - sy) / SHOT_H - 0.5f;
                    if (fabsf(bx) > 0.36f || fabsf(by) > 0.36f || sqrtf(bx * bx + by * by) < 0.17f) bg = C_MUTED;
                }
            }
            if (in_panel) {
                int picked = row_s >= 0 && panel_is_selected(row_s, row_idx);         // a row you selected
                if (picked && fx >= left + 6 && fx < left + 8)       bg = C_FG;       // the 2px bar that marks it
                else if (picked && fx >= left + 6 && fx < right - 6) bg = C_SELECT;
                else if (on_row && fx >= left + 6 && fx < right - 6) bg = C_ACCENT;    // ...the row under the mouse its accent
                else if (badge >= 0 && fx >= badge_x0[badge] && fx < badge_x1[badge]) bg = C_SECOND;
                else if (sep && fx >= left + 12 && fx < right - 12)  bg = C_SEP;       // a hairline under each header
            }
            if (d > -1.0f) bg = C_BORDER;                              // the box's own hairline border
            float R = bg[0] * (1 - cov) + tr * 255, G = bg[1] * (1 - cov) + tg * 255, B = bg[2] * (1 - cov) + tb * 255;

            if (!in_panel) {
                float dd = sqrtf((fx - dot_x) * (fx - dot_x) + (fy - pill_cy) * (fy - pill_cy)) - dot_r;
                float dot = app_clampf(0.5f - dd, 0, 1);
                if (have_icon) dot = 0;                                 // your picture replaces the dot
                R = R * (1 - dot) + dot_R * dot;                        // text + the dot
                G = G * (1 - dot) + dot_G * dot;
                B = B * (1 - dot) + dot_B * dot;
                if (have_icon && fx >= icon_left && fx < icon_left + icon_size && fy >= icon_top && fy < icon_top + icon_size) {
                    float c[4];
                    float to_mid = sqrtf((fx - dot_x) * (fx - dot_x) + (fy - pill_cy) * (fy - pill_cy));
                    float round = app_clampf(icon_size / 2 - to_mid + 0.5f, 0, 1);  // cut it into a circle, smooth edge
                    app_icon_at((fx - icon_left) / icon_size * ICON - 0.5f, (fy - icon_top) / icon_size * ICON - 0.5f, c);
                    float k = icon_strength * round;
                    float ia = c[0] * k;                                // lay the picture on top
                    R = c[1] * k * 255 + R * (1 - ia);
                    G = c[2] * k * 255 + G * (1 - ia);
                    B = c[3] * k * 255 + B * (1 - ia);
                }
            }
            float a = inside * island_bright;                         // Windows wants "premultiplied" colors
            *p = ((unsigned)(a * 255) << 24) | ((unsigned)(R * a) << 16) | ((unsigned)(G * a) << 8) | (unsigned)(B * a);
        }
    }

    // The card and the menu sit over the panel, so their words are written AFTER the panel's own pixel
    // pass - otherwise that pass erases them. (That was the v2.1 bug: the menu never showed.)
    // Only what is up NOW is wiped here: wiping where it used to be would leave a see-through hole.
    if (preview_fade > 0.01f && pv_cur) draw_wipe_rect(pv_x - 2, pv_y - 2, PREVIEW + 5, PREVIEW + 5);
    if (menu_open) draw_wipe_rect(menu_x - 2, menu_y - 2, MENU_W + 5, MENU_H + 5);
    if (preview_fade > 0.01f && pv_cur && pv_cur->kind == PV_TEXT) {     // the start of a .txt, wrapped by Windows
        SelectObject(canvas, font_pv);
        SetTextColor(canvas, GDI(C_FG));
        RECT box = { pv_x + PREVIEW_PAD + 2, pv_y + PREVIEW_PAD + 2, pv_x + PREVIEW - PREVIEW_PAD - 2, pv_y + PREVIEW - PREVIEW_PAD - 2 };
        DrawTextW(canvas, pv_cur->text, -1, &box, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
    }
    if (preview_fade > 0.01f && pv_cur && (pv_cur->loading || pv_cur->failed)) {
        // the file is still being read (or could not be read): show its name, so the card is never just missing
        SelectObject(canvas, font_row);
        SetTextColor(canvas, GDI(C_FG));
        RECT nm = { pv_x + PREVIEW_PAD + 2, pv_y + PREVIEW_PAD + 2, pv_x + PREVIEW - PREVIEW_PAD - 2, pv_y + PREVIEW_PAD + 24 };
        DrawTextW(canvas, draw_basename(pv_cur->path), -1, &nm, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(canvas, font_foot);
        SetTextColor(canvas, GDI(C_MUTED));
        RECT mid = { pv_x + PREVIEW_PAD + 2, pv_y + PREVIEW / 2 - 12, pv_x + PREVIEW - PREVIEW_PAD - 2, pv_y + PREVIEW / 2 + 12 };
        DrawTextW(canvas, pv_cur->failed ? L"could not read this file" : L"loading\u2026", -1, &mid, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
    }
    GdiFlush();

    draw_preview_card();                                               // the card sits beside the box, never inside it
    pv_drawn = (preview_fade > 0.01f && pv_cur);
    pv_drawn_x = pv_x; pv_drawn_y = pv_y;
    if (menu_open) {                                                   // clean paper first, or the picture shows through the menu
        draw_wipe_rect(menu_x - 2, menu_y - 2, MENU_W + 5, MENU_H + 5);
        draw_menu_text();
        GdiFlush();
    }
    draw_menu_card();                                                  // the menu goes on top of everything
    menu_drawn = menu_open;
    menu_drawn_x = menu_x; menu_drawn_y = menu_y;

    if (hud_on || hud_drawn) hud_draw();
    hud_drawn = hud_on;

    // 3) hand the picture to Windows. Clear pixels are see-through AND click-through.
    //
    // The window is only as big as it has to be. While the panel is open it keeps one size (making
    // it bigger and smaller during an animation makes the animation stutter), and Windows is told
    // which part of it changed. The canvas itself never moves: see app_msg_point() in island.c.
    typedef struct { int x0, y0, x1, y1; } Box;
    static Box shown, win_was;                                          // what was visible last time; the window's place then
    Box now = { bx0 < 0 ? 0 : bx0, 0, bx1, box_y1 };
#define COVER(b, x, y, w, h) do { \
        if ((x) < (b).x0) (b).x0 = (x); \
        if ((x) + (w) > (b).x1) (b).x1 = (x) + (w); \
        if ((y) + (h) > (b).y1) (b).y1 = (y) + (h); } while (0)
    if (preview_fade > 0.01f && pv_cur) COVER(now, pv_x - 3, pv_y - 3, PREVIEW + 6, PREVIEW + 6);
    if (menu_open) COVER(now, menu_x - 3, menu_y - 3, MENU_W + 6, MENU_H + 6);
    if (hud_on) COVER(now, HUD_X, HUD_Y, HUD_W, HUD_H);
    Box place = now;
    if (panel_goal > 0 || panel_h > 0) {
        COVER(place, W / 2 - PANEL_W / 2 - 24, 0, PANEL_W + 48, (int)(TOP + (pill_h > goal_h ? pill_h : goal_h) + panel_full_h() + 40));
        COVER(place, win_was.x0, 0, win_was.x1 - win_was.x0, win_was.y1);    // never smaller until it has closed
    }
    if (place.x0 < 0) place.x0 = 0;
    place.x0 = place.x0 / 64 * 64; place.x1 = (place.x1 + 63) / 64 * 64; place.y1 = (place.y1 + 63) / 64 * 64;
    if (place.x0 == 0) place.x1 = W;                                         // a card on one side: room for the other side too
    if (place.x1 >= W) { place.x1 = W; place.x0 = 0; }
    if (place.y1 > H) place.y1 = H;
    int same_place = memcmp(&place, &win_was, sizeof place) == 0;
    Box part = now;                                                          // what changed: where it is, and where it was
    COVER(part, shown.x0, 0, shown.x1 - shown.x0, shown.y1);
#undef COVER
    if (pulse_only) part = (Box){ bx0, 0, bx1, y1 };
    if (part.x0 < place.x0) part.x0 = place.x0;
    if (part.x1 > place.x1) part.x1 = place.x1;
    if (part.y1 > place.y1) part.y1 = place.y1;
    shown = now; win_was = place;
    int dx0 = place.x0, dx1 = place.x1, dy0 = 0, dy1 = place.y1;

    POINT dst = { win_x + dx0, win_y + dy0 };
    POINT from = { dx0, dy0 };
    SIZE size = { dx1 - dx0, dy1 - dy0 };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    double t_up = app_now_ms();
    RECT changed = { part.x0 - dx0, 0, part.x1 - dx0, part.y1 };
    UPDATELAYEREDWINDOWINFO info = { sizeof info, NULL, &dst, &size, canvas, &from, 0, &blend, ULW_ALPHA, same_place ? &changed : NULL };
    UpdateLayeredWindowIndirect(win, &info);
    upload_ms = (float)(app_now_ms() - t_up);
    upload_kb = same_place ? (part.x1 - part.x0) * part.y1 * 4 / 1024 : (int)(size.cx * size.cy * 4 / 1024);
    frame_count++;
}
