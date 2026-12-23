// oledrag.c - dragging a file OUT of the island, exactly like Explorer does it.
//
// Windows makes the file object, the picture that follows the pointer and the cursors.
// We only say which file.
//
// (Until v3.1 all of that was written by hand here, on a thread of its own. It never told
// Windows that the button had come up, so a drag could start but never drop.)
//
// It must run on the thread that owns the window: that is the one Windows sends the mouse to.
// oledrag_run() comes back when the drag is over. Meanwhile Windows keeps delivering our timer,
// so the island goes on closing and moving.

#include "island.h"
#include <ole2.h>

static const IID iid_shell_item  = { 0x43826d1e, 0xe718, 0x42ee, { 0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe } };
static const IID iid_data_object = { 0x0000010e, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
static const GUID bhid_data      = { 0xb8c0bd9f, 0xed24, 0x455c, { 0x83, 0xe6, 0xd5, 0x39, 0x0c, 0x4f, 0xe8, 0xc4 } };

// ---------- a drop source of our own, for a Windows that does not bring one ----------
// It answers one question, over and over: is the drag still going?
static HRESULT WINAPI src_query(IDropSource *me, REFIID id, void **out) { (void)id; *out = me; return S_OK; }
static ULONG WINAPI src_add(IDropSource *me) { (void)me; return 2; }          // it lives as long as the program
static ULONG WINAPI src_release(IDropSource *me) { (void)me; return 1; }
static HRESULT WINAPI src_continue(IDropSource *me, BOOL esc, DWORD keys) {
    (void)me;
    if (esc) return DRAGDROP_S_CANCEL;
    int down = (keys & MK_LBUTTON) != 0;
    if (!GetSystemMetrics(SM_SWAPBUTTON) && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) down = 0;   // the button right now
    return down ? S_OK : DRAGDROP_S_DROP;                                     // you let go: drop it
}
static HRESULT WINAPI src_cursor(IDropSource *me, DWORD effect) { (void)me; (void)effect; return DRAGDROP_S_USEDEFAULTCURSORS; }
static IDropSourceVtbl src_calls = { src_query, src_add, src_release, src_continue, src_cursor };
static IDropSource own_source = { &src_calls };

int oledrag_run(const wchar_t *path) {                  // 1 = dropped somewhere, 0 = cancelled, -1 = could not start
    IShellItem *item = NULL;
    IDataObject *data = NULL;
    if (SHCreateItemFromParsingName(path, NULL, &iid_shell_item, (void **)&item) != S_OK || !item) return -1;
    HRESULT hr = item->lpVtbl->BindToHandler(item, NULL, &bhid_data, &iid_data_object, (void **)&data);
    item->lpVtbl->Release(item);
    if (FAILED(hr) || !data) return -1;
    DWORD effect = DROPEFFECT_NONE;
    // copy only: a drag out of the island can never move or delete your file
    hr = SHDoDragDrop(win, data, NULL, DROPEFFECT_COPY, &effect);
    if (hr != DRAGDROP_S_DROP && hr != DRAGDROP_S_CANCEL)          // it could not start: once more, with our own source
        hr = DoDragDrop(data, &own_source, DROPEFFECT_COPY, &effect);
    data->lpVtbl->Release(data);
    if (hr == DRAGDROP_S_DROP) return effect != DROPEFFECT_NONE;
    return hr == DRAGDROP_S_CANCEL ? 0 : -1;
}
