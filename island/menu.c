// menu.c - the right-click menu: its items, which are enabled, where it sits
//           and what each one does.

#include "island.h"


int menu_item_at(int mx, int my) {                   // which row is under this point? -1 = not on the menu
    if (!menu_open) return -1;
    if (mx < menu_x || mx >= menu_x + MENU_W || my < menu_y || my >= menu_y + MENU_H) return -1;
    int r = (my - menu_y - MENU_PAD) / MENU_ROW;
    return r >= 0 && r < MENU_ITEMS ? r : -1;
}
int menu_item_enabled(int item) {
    if (item == MI_OPEN || item == MI_COPY || item == MI_CUT || item == MI_DELETE) return sel_count > 0;
    if (item == MI_PASTE) return menu_paste_ok;
    return 1;                                               // Select all always works
}
static void menu_place(int mx, int my) {                    // at the pointer, never off the window
    int x = mx + 4, y = my + 4;
    if (x + MENU_W > W - 4) x = mx - MENU_W - 4;
    if (x < 4) x = 4;
    if (y + MENU_H > H - 4) y = my - MENU_H - 4;
    if (y < TOP + 2) y = TOP + 2;
    menu_x = x; menu_y = y;
}
void menu_close(void) { menu_open = 0; menu_hover = -1; app_content_changed(); }

void menu_run(int item, int s) {                     // the same actions the keyboard does
    switch (item) {
    case MI_OPEN:       actions_open_first_selected(); break;
    case MI_COPY:       if (actions_clipboard_put(0)) { wchar_t m[64]; swprintf(m, 64, L"copied %d file%s", sel_count, sel_count == 1 ? L"" : L"s"); app_status(m); } break;
    case MI_CUT:        if (actions_clipboard_put(1)) { wchar_t m[64]; swprintf(m, 64, L"cut %d file%s", sel_count, sel_count == 1 ? L"" : L"s"); app_status(m); } break;
    case MI_PASTE:      actions_clipboard_paste(s); break;
    case MI_DELETE:     actions_delete_selected(); break;
    case MI_SELECT_ALL: panel_select_page(s); break;
    case MI_QUIT:       DestroyWindow(win); break;               // so you never need Task Manager
    }
}
void menu_open_at(int mx, int my) {
    menu_place(mx, my);
    menu_open = 1;
    menu_hover = -1;
    menu_paste_ok = actions_clipboard_has();
    app_content_changed();
}
