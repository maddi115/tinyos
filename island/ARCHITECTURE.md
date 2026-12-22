# island - how it is put together (v2.4)

Ten files, one program. Four layers, one loop.

```
  Windows messages ──▶ app_on_event()  ─┐
                                        ├─▶ app_tick()  (every 16 ms)
  WM_TIMER 16 ms ───────────────────────┘        │
                                             │
   ┌─────────────────────────────────────────┼──────────────────────────────────┐
   │  1. app_cable()    read the port from maddis-os                          │
   │  2. springs        the pill and the panel move toward their goal          │
   │  3. hover          GetCursorPos → panel_hit_test() → open or close        │
   │  4. rescan         read the three folders (every 2 s, only while open)     │
   │  5. preview        collect what finished → ask for the file under the mouse│
   │  6. the island     open or close it (gesture.c) - and the drag, if any      │
   │  7. draw_frame()   everything below                                        │
   └───────────────────────────────────────────────────────────────────────────┘
                                             │
   ┌─────────────────────────────────────────▼──────────────────────────────────┐
   │  draw_frame():  wipe the regions  →  Windows writes the words  →  a        │
   │           per-pixel pass composites the rounded box, the card and the menu  │
   │           →  UpdateLayeredWindow(ULW_ALPHA)                                │
   └───────────────────────────────────────────────────────────────────────────┘
```

## The files

| file | what it owns | Windows? |
|---|---|---|
| `island.h` | the shared vocabulary: constants, types, the palette, the externs | yes |
| `island.c` | the app: the window, the loop, the cable to maddis-os, the fonts | yes |
| `panel.c` | the file list: scanning, paging, the selection, the hit-testing | mostly |
| `actions.c` | what you can do to a file: open, copy, cut, paste, delete, screenshot | yes |
| `preview.c` | the preview card: the cache, the worker thread, the decoders | yes |
| `pvstate.c` / `pvstate.h` | **the hand-off between the worker and the UI - pure C, no Windows** | **no** |
| `menu.c` | the right-click menu: what is in it, what is greyed out | mostly |
| `draw.c` | every pixel: the rounded box, the panel words, the card, the menu | yes |
| `gesture.c` / `gesture.h` | **the drag and the island's own life - pure C, no Windows** | **no** |
| `oledrag.c` | dragging a file OUT: the OLE data object, the drop source, the drag image | yes |

## The preview pipeline

This is the part that broke in v2.2, so it is worth drawing.

```
   UI thread                                worker thread
   ─────────                                ─────────────
   preview_request(path)
     │  pv_request()  ── one job, never ──▶  pv_take_next()
     │  clears a result                   │  GdiplusStartup() + CoInitializeEx()
     ▼                                    │  decode (GDI+ / shell thumbnail / ReadFile)
   preview_poll()                          │  pv_wants() between the stages  ── cancelled? stop
     │  pv_collect()  ◀── the picture ────  pv_finish()  (picture and flag together,
     │  takes it once                      │              under one lock)
     ▼
   the cache ──▶ the card
```

Three rules make it safe, and all three live in `pvstate.c`:

1. **Ask never clears.** `pv_request()` cannot touch a finished result, so the order "collect, then ask"
   can never lose a picture.
2. **One job per file.** Asking for a file that is already being read does nothing.
3. **Generations.** Every request gets a number. A result whose number is not the current one is dropped,
   so a late picture can never land on the wrong file.

## The drag, and the island's own life

Two new pieces, one pure and one Windows.

### The island's life (pure C, `gesture.c`)

The island is always on screen. It dims to a third when the pointer is away and lights up again when
you come back. The rules are in `gesture.c`, so they can be checked on Linux:

```
   every frame:  isl_update(over, hot, suppress, now)
                    over     = the pointer is on the island
                    hot      = the pointer is in the top 12 px, in the middle 560
                    suppress = a drag, a menu or a message must keep it lit
                  isl_tick(dt)   the brightness eases toward its goal (0.25 s)
```

The window is **never** hidden. v2.4 hid the whole island when the pointer left, and a program that
disappears looks like a program that crashed - so the pill stays, dimmed, and only the **panel**
closes when you move away. The panel closing is the useful half of that idea, and it was already
there in v2.3; the island vanishing was the half that made the program look dead.

### The drag out (Windows, `oledrag.c`)

Press a file row, move more than 4 px, and the file lifts off:

```
   the UI thread                        the drag thread
   ────────────                         ─────────────
   WM_LBUTTONDOWN → gr_press()         OleInitialize()      (a drag needs an apartment)
   the pointer moves → gr_move()       IDataObject  →  CF_HDROP (one file)
   oledrag_start(path)                  the file's icon → the drag image
        │                               DoDragDrop()        ← blocks until the drop
        │  oledrag_poll()  every frame  │
        └── the island keeps drawing ───┘  the result comes back through the job
```

Two things that are easy to get wrong, and are therefore fixed in the code:

- **`DoDragDrop()` blocks.** It runs on its own thread, so the island keeps animating while you carry
  the file around the screen.
- **The drag only copies.** The island offers `DROPEFFECT_COPY` and nothing else, so a drop can never
  move, rename or delete anything.

## The layers

| layer | what lives there | tested without Windows? |
|---|---|---|
| **state** | every global: the file lists, the page numbers, the selection, the menu, the preview cache, the palette, the fonts | no |
| **pure logic** | paging, hit-testing, section geometry, selection rules, file-type rules, card placement, **the preview state machine**, **the drag and the island's open/close rules** | **yes - that is the Linux harness (422 checks)** |
| **Windows services** | scanning folders, opening files, copying, the clipboard, the Recycle Bin, decoding pictures, reading text | no |
| **the renderer** | the per-pixel compositing of the box, the card and the menu | no |

The important property: **the pure-logic layer has no Windows in it at all.** That is why the paging, the
selection, the card placement, - since v2.3 - the thread hand-off and - since v2.4 - the drag gesture and
the island's own life can all be checked on Linux.

## The rendering model (the unusual part)

There are no child windows and no widgets. The whole island is **one 32-bit bitmap** repainted 60 times
a second:

1. the regions that changed since last frame are wiped to zero alpha,
2. Windows writes the words into the bitmap (the file names, the card's text, the menu),
3. a per-pixel pass composites the rounded box, the card and the menu,
4. the bitmap goes to `UpdateLayeredWindow` - every pixel with zero alpha is see-through *and*
   click-through, which is how a frameless, always-on-top, transparent island is possible at all.

The words are written **after** the panel's pixel pass, never before: that ordering was the v2.1 bug that
hid the right-click menu, and it hides the card's text the same way.

## What is clean

- The pure-logic layer is genuinely separate and is tested on Linux.
- One set of rules for the actions: the keyboard, the right-click menu and a drop all call the same code.
- The palette lives in one place (`C_BG`, `C_CARD`, `C_BORDER`, `C_FG`, `C_MUTED`, `C_ACCENT`,
  `C_SELECT`, `C_SECOND`, `C_FOOT`, `C_CARD_EDGE`) and the same tokens drive both the per-pixel pass
  and the text.

## What has grown messy, honestly

1. **The cache and the state are still global and mutable.** The panel's file list, the selection and the
   preview cache are all plain arrays with no ownership.
2. **The Preview struct is copied a lot.** 365 KB per picture, copied into the cache when it is collected.
   It is one copy per file, so it does not matter yet - but it is the thing to fix first if the cache grows.
3. **The worker cannot be interrupted mid-decode.** It checks between the stages, so a huge PNG is still
   read to the end before the cancel is noticed. GDI+'s async decoders would fix that properly.
4. **The card is a special case in three places** (the request, the collect and the draw) because it can
   be in three states: a picture, loading, or failed.
5. **The window is still one namespace.** The OS side is `kernel.c` (913) + `arch/host/host.c` (295); the
   island is ten files and about 2,750 lines.
6. **The OLE objects are hand-written.** `oledrag.c` writes `IDataObject`, `IDropSource` and
   `IEnumFORMATETC` as plain vtables in C, because the repo is plain C. It works, but every method is
   one typo away from a crash.

## How it would look if it were built today

Not doing it now - this is the shape to aim for when there is time:

- `island_core.c` - pure C: the file list, the paging, the selection, the preview state machine, the
  wording. No Windows at all, so it runs (and is tested) anywhere.
- `island_win32.c` - the platform layer: the window, the fonts, the decoders, the clipboard, the shell.
- Then a Linux and a macOS island are a second platform file, not a second program.
