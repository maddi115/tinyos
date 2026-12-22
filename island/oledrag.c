// oledrag.c - dragging a file OUT of the island (OLE drag and drop, as the source).
//
// The island can already receive files (DragAcceptFiles + WM_DROPFILES). This is the
// other half: press a file row, move, and the file lifts off and follows the cursor
// around the whole screen until you drop it - on the Desktop, into a folder in
// Explorer, into a chat app.
//
// Two things make this work:
//
//   1. The drag runs on its OWN thread. DoDragDrop() blocks until the drop is over,
//      and the island has to keep drawing while you carry the file around.
//   2. The data is CF_HDROP - the same format Explorer itself hands over - so every
//      program that accepts a file from Explorer accepts this one too.
//
// The drag only ever COPIES: the island offers DROPEFFECT_COPY and nothing else, so a
// drop can never move, rename or delete anything.
//
// The GUIDs are written out here, so the program needs no GUID library (no -luuid).

#include "island.h"
#include <ole2.h>
#include <oleidl.h>
#include <stdlib.h>

static const IID   iid_iunknown     = { 0x00000000, 0x0000, 0x0000, { 0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46 } };
static const IID   iid_data_object  = { 0x0000010e, 0x0000, 0x0000, { 0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46 } };
static const IID   iid_drop_source  = { 0x00000121, 0x0000, 0x0000, { 0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46 } };
static const IID   iid_drag_helper  = { 0xde5bf786, 0x477a, 0x11d2, { 0x83,0x9d,0x00,0xc0,0x4f,0xd9,0x18,0xd0 } };
static const IID   iid_shell_image  = { 0xbcc18b79, 0xba16, 0x442f, { 0x80,0xc4,0x8a,0x59,0xc3,0x0c,0x46,0x3b } };
static const IID   iid_enum_format  = { 0x00000103, 0x0000, 0x0000, { 0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46 } };
static const CLSID clsid_drag_helper= { 0x4657278a, 0x411b, 0x11d2, { 0x83,0x9a,0x00,0xc0,0x4f,0xd9,0x18,0xd0 } };

#define DRAG_ICON 48            // the file's icon, this big, follows the cursor

// ---------- what the drag is carrying ----------
typedef struct {
    LONG refs;                              // the two objects below share this count
    wchar_t path[MAX_PATH * 2 + 2];         // the one file being dragged
    HBITMAP image;                          // the drag image (the file's icon)
    int dropped;                            // 1 = the file was dropped somewhere
    DWORD effect;                           // what the target did with it
} DragState;

typedef struct {
    const IDataObjectVtbl *vtbl;
    DragState *st;
} DataObj;

typedef struct {
    const IDropSourceVtbl *vtbl;
    DragState *st;
} DropSrc;

typedef struct {
    const IEnumFORMATETCVtbl *vtbl;
    LONG refs;
    int index;
} FmtEnum;

// the ones the query-interface functions need before they are written down
static ULONG WINAPI data_add_ref(IDataObject *This);
static ULONG WINAPI data_release(IDataObject *This);
static ULONG WINAPI src_add_ref(IDropSource *This);
static ULONG WINAPI src_release(IDropSource *This);

// ---------- the little enumerator: the island offers exactly one format ----------
static const FORMATETC drag_format = {
    .cfFormat = CF_HDROP,
    .ptd = NULL,
    .dwAspect = DVASPECT_CONTENT,
    .lindex = -1,
    .tymed = TYMED_HGLOBAL
};

static HRESULT WINAPI fmt_query_interface(IEnumFORMATETC *This, REFIID riid, void **out);
static ULONG   WINAPI fmt_add_ref(IEnumFORMATETC *This);
static ULONG   WINAPI fmt_release(IEnumFORMATETC *This);
static HRESULT WINAPI fmt_next(IEnumFORMATETC *This, ULONG celt, FORMATETC *rgelt, ULONG *pcelt);
static HRESULT WINAPI fmt_skip(IEnumFORMATETC *This, ULONG celt);
static HRESULT WINAPI fmt_reset(IEnumFORMATETC *This);
static HRESULT WINAPI fmt_clone(IEnumFORMATETC *This, IEnumFORMATETC **out);

static const IEnumFORMATETCVtbl fmt_vtbl = {
    fmt_query_interface, fmt_add_ref, fmt_release, fmt_next, fmt_skip, fmt_reset, fmt_clone
};

static HRESULT WINAPI fmt_query_interface(IEnumFORMATETC *This, REFIID riid, void **out) {
    if (!out) return E_INVALIDARG;
    if (IsEqualIID(riid, &iid_iunknown) || IsEqualIID(riid, &iid_enum_format)) {
        *out = This;
        fmt_add_ref(This);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI fmt_add_ref(IEnumFORMATETC *This) {
    FmtEnum *self = (FmtEnum *)This;
    return (ULONG)InterlockedIncrement(&self->refs);
}
static ULONG WINAPI fmt_release(IEnumFORMATETC *This) {
    FmtEnum *self = (FmtEnum *)This;
    LONG n = InterlockedDecrement(&self->refs);
    if (n <= 0) free(self);
    return (ULONG)(n > 0 ? n : 0);
}
static HRESULT WINAPI fmt_next(IEnumFORMATETC *This, ULONG celt, FORMATETC *rgelt, ULONG *pcelt) {
    FmtEnum *self = (FmtEnum *)This;
    ULONG made = 0;
    if (!rgelt) return E_INVALIDARG;
    while (made < celt && self->index < 1) {
        rgelt[made] = drag_format;
        self->index++;
        made++;
    }
    if (pcelt) *pcelt = made;
    return made ? S_OK : S_FALSE;
}
static HRESULT WINAPI fmt_skip(IEnumFORMATETC *This, ULONG celt) {
    FmtEnum *self = (FmtEnum *)This;
    self->index += (int)celt;
    if (self->index > 1) self->index = 1;
    return S_OK;
}
static HRESULT WINAPI fmt_reset(IEnumFORMATETC *This) { ((FmtEnum *)This)->index = 0; return S_OK; }
static HRESULT WINAPI fmt_clone(IEnumFORMATETC *This, IEnumFORMATETC **out) {
    if (!out) return E_INVALIDARG;
    FmtEnum *copy = (FmtEnum *)malloc(sizeof *copy);
    if (!copy) return E_OUTOFMEMORY;
    copy->vtbl = &fmt_vtbl;
    copy->refs = 1;
    copy->index = ((FmtEnum *)This)->index;
    *out = (IEnumFORMATETC *)copy;
    return S_OK;
}

// ---------- the data object: the file itself, in Explorer's own format ----------
static HGLOBAL drag_hdrop(const wchar_t *path) {
    size_t chars = wcslen(path) + 2;                     // the path and the two ending zeros
    HGLOBAL h = GlobalAlloc(GHND, sizeof(DROPFILES) + chars * sizeof(wchar_t));
    if (!h) return NULL;
    DROPFILES *df = (DROPFILES *)GlobalLock(h);
    if (!df) { GlobalFree(h); return NULL; }
    memset(df, 0, sizeof *df);
    df->pFiles = sizeof(DROPFILES);
    df->fWide = TRUE;
    wchar_t *p = (wchar_t *)((char *)df + sizeof(DROPFILES));
    wcscpy(p, path);
    p[wcslen(path)] = 0;                                  // and the list ends with a second zero
    GlobalUnlock(h);
    return h;
}

static HRESULT WINAPI data_query_interface(IDataObject *This, REFIID riid, void **out) {
    if (!out) return E_INVALIDARG;
    if (IsEqualIID(riid, &iid_iunknown) || IsEqualIID(riid, &iid_data_object)) {
        *out = This;
        data_add_ref(This);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI data_add_ref(IDataObject *This) {
    DataObj *self = (DataObj *)This;
    return (ULONG)InterlockedIncrement(&self->st->refs);
}
static ULONG WINAPI data_release(IDataObject *This) {
    DataObj *self = (DataObj *)This;
    LONG n = InterlockedDecrement(&self->st->refs);
    // the drag image is NOT freed here: the shell paints it for the whole drag.
    // the drag thread frees it, once DoDragDrop() has come back.
    return (ULONG)(n > 0 ? n : 0);
}
static HRESULT WINAPI data_get_data(IDataObject *This, FORMATETC *fmt, STGMEDIUM *med) {
    DataObj *self = (DataObj *)This;
    if (!fmt || !med) return E_INVALIDARG;
    if (fmt->cfFormat != CF_HDROP) return DV_E_FORMATETC;
    memset(med, 0, sizeof *med);
    med->tymed = TYMED_HGLOBAL;
    med->hGlobal = drag_hdrop(self->st->path);
    if (!med->hGlobal) return E_OUTOFMEMORY;
    return S_OK;
}
static HRESULT WINAPI data_get_data_here(IDataObject *This, FORMATETC *fmt, STGMEDIUM *med) {
    return data_get_data(This, fmt, med);
}
static HRESULT WINAPI data_query_get_data(IDataObject *This, FORMATETC *fmt) {
    (void)This;
    if (!fmt) return E_INVALIDARG;
    return fmt->cfFormat == CF_HDROP ? S_OK : DV_E_FORMATETC;
}
static HRESULT WINAPI data_get_canonical(IDataObject *This, FORMATETC *in, FORMATETC *out) {
    (void)This;
    if (!in || !out) return E_INVALIDARG;
    *out = *in;
    return S_OK;
}
static HRESULT WINAPI data_set_data(IDataObject *This, FORMATETC *fmt, STGMEDIUM *med, BOOL release_it) {
    (void)This; (void)fmt;
    // the drag helper loads private formats through here; take them and say nothing
    if (release_it && med) ReleaseStgMedium(med);
    return S_OK;
}
static HRESULT WINAPI data_enum_format_etc(IDataObject *This, DWORD dir, IEnumFORMATETC **out) {
    (void)This;
    if (!out) return E_INVALIDARG;
    if (dir != DATADIR_GET) return E_NOTIMPL;
    FmtEnum *e = (FmtEnum *)malloc(sizeof *e);
    if (!e) return E_OUTOFMEMORY;
    e->vtbl = &fmt_vtbl;
    e->refs = 1;
    e->index = 0;
    *out = (IEnumFORMATETC *)e;
    return S_OK;
}
static HRESULT WINAPI data_dadvise(IDataObject *This, FORMATETC *fmt, DWORD adv, IAdviseSink *sink, DWORD *cookie) {
    (void)This; (void)fmt; (void)adv; (void)sink;
    if (cookie) *cookie = 0;
    return E_NOTIMPL;
}
static HRESULT WINAPI data_dunadvise(IDataObject *This, DWORD cookie) { (void)This; (void)cookie; return E_NOTIMPL; }
static HRESULT WINAPI data_enum_dadvise(IDataObject *This, IEnumSTATDATA **out) {
    (void)This;
    if (out) *out = NULL;
    return E_NOTIMPL;
}

static const IDataObjectVtbl data_vtbl = {
    data_query_interface, data_add_ref, data_release,
    data_get_data, data_get_data_here, data_query_get_data, data_get_canonical,
    data_set_data, data_enum_format_etc, data_dadvise, data_dunadvise, data_enum_dadvise
};

// ---------- the drop source: how the drag feels ----------
static HRESULT WINAPI src_query_interface(IDropSource *This, REFIID riid, void **out) {
    if (!out) return E_INVALIDARG;
    if (IsEqualIID(riid, &iid_iunknown) || IsEqualIID(riid, &iid_drop_source)) {
        *out = This;
        src_add_ref(This);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI src_add_ref(IDropSource *This) {
    DropSrc *self = (DropSrc *)This;
    return (ULONG)InterlockedIncrement(&self->st->refs);
}
static ULONG WINAPI src_release(IDropSource *This) {
    DropSrc *self = (DropSrc *)This;
    LONG n = InterlockedDecrement(&self->st->refs);
    return (ULONG)(n > 0 ? n : 0);
}
static HRESULT WINAPI src_query_continue(IDropSource *This, BOOL escape, DWORD keys) {
    (void)This; (void)keys;
    // S_OK keeps the drag going, DRAGDROP_S_CANCEL ends it (that is what Esc does)
    return escape ? DRAGDROP_S_CANCEL : S_OK;
}
static HRESULT WINAPI src_give_feedback(IDropSource *This, DWORD effect) {
    (void)This; (void)effect;
    return DRAGDROP_S_USEDEFAULTCURSORS;
}

static const IDropSourceVtbl src_vtbl = {
    src_query_interface, src_add_ref, src_release, src_query_continue, src_give_feedback
};

// =====================================================================
// THE DRAG IMAGE: the file's own icon, the way Explorer shows it
// =====================================================================

// the file's icon, straight from the shell
static HBITMAP drag_icon(const wchar_t *path, int size) {
    IShellItemImageFactory *f = NULL;
    if (SHCreateItemFromParsingName(path, NULL, &iid_shell_image, (void **)&f) != S_OK || !f) return NULL;
    SIZE want = { size, size };
    HBITMAP bmp = NULL;
    HRESULT hr = f->lpVtbl->GetImage(f, want, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bmp);
    f->lpVtbl->Release(f);
    if (hr != S_OK || !bmp) return NULL;
    return bmp;
}

// the same icon as a 32bpp bitmap with straight (not multiplied) alpha, which is
// what the drag helper wants
static HBITMAP drag_flatten(HBITMAP icon) {
    BITMAP bm;
    if (!GetObjectW(icon, sizeof bm, &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) return NULL;
    int w = bm.bmWidth, h = bm.bmHeight;
    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;                           // top row first
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    unsigned char *src = (unsigned char *)malloc((size_t)w * h * 4);
    if (!src) return NULL;
    HDC dc = GetDC(NULL);
    int got = GetDIBits(dc, icon, 0, (UINT)h, src, &bi, DIB_RGB_COLORS);
    ReleaseDC(NULL, dc);
    if (got != h) { free(src); return NULL; }

    HDC mem = CreateCompatibleDC(NULL);
    if (!mem) { free(src); return NULL; }
    void *bits = NULL;
    HBITMAP out = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!out || !bits) {
        if (out) DeleteObject(out);
        DeleteDC(mem);
        free(src);
        return NULL;
    }
    // Is the icon's colour multiplied by its alpha? If any colour is brighter than its
    // own alpha, it is not - and dividing it out again would only make a halo.
    int multiplied = 1;
    for (int i = 0; i < w * h; i++) {
        unsigned char a = src[i * 4 + 3];
        if (a == 0 || a == 255) continue;
        if (src[i * 4] > a || src[i * 4 + 1] > a || src[i * 4 + 2] > a) { multiplied = 0; break; }
    }
    unsigned char *dst = (unsigned char *)bits;
    for (int i = 0; i < w * h; i++) {
        unsigned char a = src[i * 4 + 3];
        if (a == 0) { dst[i * 4] = dst[i * 4 + 1] = dst[i * 4 + 2] = dst[i * 4 + 3] = 0; continue; }
        if (a == 255 || !multiplied) { memcpy(&dst[i * 4], &src[i * 4], 4); continue; }
        for (int k = 0; k < 3; k++) {                      // take the multiplied colour back out
            int v = (src[i * 4 + k] * 255 + a / 2) / a;
            dst[i * 4 + k] = (unsigned char)(v > 255 ? 255 : v);
        }
        dst[i * 4 + 3] = a;
    }
    free(src);
    DeleteDC(mem);
    return out;
}

// hand the picture to OLE, so the file's icon follows the cursor
static void drag_set_image(DragState *st, IDataObject *data) {
    HBITMAP icon = drag_icon(st->path, DRAG_ICON);
    if (!icon) return;
    HBITMAP image = drag_flatten(icon);
    DeleteObject(icon);
    if (!image) return;
    st->image = image;
    IDragSourceHelper *helper = NULL;
    if (SUCCEEDED(CoCreateInstance(&clsid_drag_helper, NULL, CLSCTX_INPROC_SERVER,
                                   &iid_drag_helper, (void **)&helper)) && helper) {
        SHDRAGIMAGE sdi;
        memset(&sdi, 0, sizeof sdi);
        BITMAP bm;
        if (GetObjectW(image, sizeof bm, &bm)) {
            sdi.sizeDragImage = (SIZE){ bm.bmWidth, bm.bmHeight };
            sdi.crColorKey = CLR_NONE;
            sdi.hbmpDragImage = image;
            sdi.ptOffset = (POINT){ 4, 4 };               // the cursor sits near the top left
            helper->lpVtbl->InitializeFromBitmap(helper, &sdi, data);
        }
        helper->lpVtbl->Release(helper);
    }
}

// =====================================================================
// THE THREAD THAT CARRIES THE FILE
// =====================================================================

typedef struct {
    DragState st;                             // the path, the image and the result live here
    HANDLE thread;
} DragJob;

static DragJob *drag_job = NULL;

static DWORD WINAPI drag_thread(LPVOID arg) {
    DragJob *job = (DragJob *)arg;
    HRESULT hr = OleInitialize(NULL);                   // a drag needs an apartment of its own
    if (SUCCEEDED(hr)) {
        DataObj data;
        DropSrc src;
        data.vtbl = &data_vtbl;
        data.st = &job->st;
        src.vtbl = &src_vtbl;
        src.st = &job->st;
        job->st.refs = 2;
        drag_set_image(&job->st, (IDataObject *)&data);
        DWORD effect = 0;
        hr = DoDragDrop((IDataObject *)&data, (IDropSource *)&src, DROPEFFECT_COPY, &effect);
        job->st.effect = effect;
        job->st.dropped = (hr == DRAGDROP_S_DROP);
        OleUninitialize();
    }
    if (job->st.image) { DeleteObject(job->st.image); job->st.image = NULL; }
    return 0;
}

// ---------- what the island calls ----------

int oledrag_start(const wchar_t *path) {                // 1 = the drag is on its way
    if (drag_job) return 0;                             // one drag at a time
    if (!path || !path[0]) return 0;
    DragJob *job = (DragJob *)calloc(1, sizeof *job);
    if (!job) return 0;
    wcsncpy(job->st.path, path, MAX_PATH * 2 + 1);      // the data object reads it from here
    job->st.path[MAX_PATH * 2 + 1] = 0;
    job->thread = CreateThread(NULL, 0, drag_thread, job, 0, NULL);
    if (!job->thread) { free(job); return 0; }
    drag_job = job;
    return 1;
}

int oledrag_poll(int *dropped) {                        // 1 = a drag just finished
    if (!drag_job) return 0;
    if (WaitForSingleObject(drag_job->thread, 0) != WAIT_OBJECT_0) return 0;   // still dragging
    if (dropped) *dropped = drag_job->st.dropped;
    CloseHandle(drag_job->thread);
    free(drag_job);
    drag_job = NULL;
    return 1;
}

void oledrag_shutdown(void) {                           // a drag that is still running
    if (!drag_job) return;
    // DoDragDrop() is modal and cannot be cancelled from here, so we wait a little -
    // and if it is still going, we leave the job alone and let the process go with it.
    if (WaitForSingleObject(drag_job->thread, 5000) == WAIT_OBJECT_0) {
        CloseHandle(drag_job->thread);
        free(drag_job);
        drag_job = NULL;
    }
}
