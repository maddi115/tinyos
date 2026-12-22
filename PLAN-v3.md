# island v3 - the performance plan (and the checklist)

**Status: PLAN ONLY. No code written yet.** This file is the hand-off for v3.

You asked for three things on 2026-12-22, and they are the three goals below:

| your answer | what it means for v3 |
|---|---|
| "whatever is the best and performant and cross platform for apple and linux too" | one codebase, three shells, **no new runtime dependency** (see §3) |
| "freeze while dimmed" | when you are away the island must cost **nothing** - no repaint, no timer, no CPU |
| "the whole machine lags" | the goal is not "the island looks smooth", it is **"the island costs the rest of your machine nothing"** |

---

## 1. What is actually wrong (measured, not guessed)

I read the whole render path and benchmarked the part that is portable C
(`/workspace/bench/bench.c` - the same pixel pass, on this sandbox's Xeon core;
your laptop's core will differ, but the ratio is the point).

| # | what is wrong | where | what it costs |
|---|---|---|---|
| **F1** | **The animation clock is fake.** Every timer tick adds a fixed `0.016f` seconds, so one tick = one frame of animation no matter how long that frame really took. The springs and every fade are per-tick constants too. | `island.c:277`, `island.c:245-249`, `island.c:343-348`, `island.c:378-385` | If a frame takes 25 ms instead of 16.7, **the motion runs 33 % slow**. Under load it gets worse. *This is the "everything just feels slow".* |
| **F2** | **The window is always 1080 x 1056 px of per-pixel alpha** - a 4.35 MB surface - and it is pushed to the compositor **every frame** (`UpdateLayeredWindow`). Most of it is empty. | `island.h:19` (W=1080), `island.c:555-557` (H), `draw.c:379-383` | **261 MB/s into DWM and 68 Mpx/s of per-pixel-alpha compositing, forever.** This is the "the whole machine lags" - DWM has to blend that surface on the CPU, on every frame, all day. |
| **F3** | **All the text is re-rendered with GDI every frame**: ~126 `DrawTextW` calls with `ANTIALIASED_QUALITY`, plus 2 `GdiFlush()` that force the font engine to finish. | `draw.c:127-201`, `draw.c:235-253` | several ms/frame for text that has not changed by a single pixel |
| **F4** | **The box is a software rasterizer with a `sqrtf` per pixel**, over the whole box, every frame. | `draw.c:288-343` | measured **4.25 ms/frame** with the panel open, **0.23 ms** with just the pill (my benchmark) |
| **F5** | **The preview card and the menu are re-rasterized per pixel every frame** while they are visible (300x300 and 168x162, `sqrtf` each). | `draw.c:86-124`, `draw.c:39-68` | ~100k more pixels of per-pixel work, for a card that does not change |
| **F6** | **Nothing ever idles.** The dot breathes (`5 + 1.2*sinf(t*3)`) and the picture pulses, so something always changes, so the island can never decide "nothing to do". | `draw.c:264-265` | 60 fps forever, even when you are not at the machine - which is why the cost in F2 never stops |
| **F7** | `WM_TIMER` at 16 ms is not tied to the display's refresh and Windows coalesces it under load. | `island.c:608` | judder: the animation stutters even when the CPU has room |
| **F8** | The folders are re-read every **2 s** while the panel is open, even while the panel is still animating. | `island.h:46`, `island.c:305` | needless disk I/O exactly while the machine is busiest |
| F9 | *The preview worker thread is fine* - it waits on an event, decodes one file, stops. **No change needed.** | `preview.c:238-243` | - |

**Put together:** with the panel open, one frame costs roughly
4.25 ms (our pixels, F4) + 3-8 ms (GDI text, F3) + 1-3 ms (the 4.35 MB upload, F2)
+ 1-2 ms (card/menu, F5) = **9-18 ms against a 16.7 ms budget**. So frames are
dropped, the fixed-step clock (F1) turns dropped frames into slow motion, and the
constant 60 fps keeps the compositor (F2) busy forever. That is the whole story of
"it feels slow and it slows down my PC".

---

## 2. What v3 must deliver (the targets, measurable)

| id | target | how it is measured |
|---|---|---|
| **P1** | **Idle = 0 % CPU.** Dimmed, nothing happening: no repaint, no timer, no compositor traffic. | Task Manager: 0.0 % CPU for `island.exe` after 10 s away |
| **P2** | **Open panel: our own work <= 4 ms/frame** (was 9-18) | the debug HUD (P8) |
| **P3** | **Upload <= 500 x 700 px** instead of 1080 x 1056 (F2) | the HUD shows the upload rectangle |
| **P4** | **Text is drawn only when it changes** (F3) | the HUD counts text redraws/second (target: 0 while you just move the mouse) |
| **P5** | **The motion is the same at any frame rate** (F1) - 30, 60 or 144 Hz, and a slow frame does not slow the animation down | open/close the panel on a busy machine: same speed |
| **P6** | **No dropped frames while the panel opens or closes** (F7) | the HUD shows max frame ms over the last second (target < 16.7) |
| **P7** | **The island costs the rest of the machine <= 1 % CPU while it is open**, 0 % while idle | Task Manager / Resource Monitor |
| **P8** | **A debug HUD** (F3 key): frame ms, our ms, upload rect, text redraws, idle/dim state | - |
| **P9** | **A performance tracker in the terminal** (`island/perf/track.sh`): it measures the island from the outside and prints **one block you can copy straight back** | `cd ~/tinyos/island/perf && ./track.sh` |

---

## 3. The cross-platform answer (and why it is this one)

**Decision: our own thin shell per OS, and NO new runtime dependency.**

Why not SDL2 (the usual answer): it would give vsync, alpha windows and input for
free, but **building SDL2 for Windows from your Ubuntu box is a weekend of work**
(mingw-w64 SDL2 packages are not in the Debian/Ubuntu repos), and your
`make island` would stop being one command. Same story for FreeType. The island
already draws into its own ARGB pixel buffer - that part is **portable C today**.

So v3 becomes:

```
island/core/    portable C: the pixel rasterizer, the layout, the animation state
                machine, the damage logic, the palette, the file panel logic
island/text/    one small text interface, three implementations:
                  win -> GDI (today's code, unchanged look)
                  mac -> CoreText
                  lin -> FreeType (system library, no build dependency for Windows)
island/win/     the Windows shell: layered window, OLE drag-out, clipboard,
                screenshot, the shell thumbnailer
island/mac/     the macOS shell: NSWindow, transparent, ignoresMouseEvents,
                NSPasteboard, screencapture
island/lin/     the Linux shell: X11 (ARGB visual, override-redirect, input
                shape for click-through), clipboard, grim/gnome-screenshot
```

Everything in `core/` is the same code on all three, so the animation, the look
and the bugs are the same everywhere. Only the shell and the text backend differ.

**What stays Windows-only in v3** (stated plainly, not hidden):

| feature | Windows | macOS | Linux | note |
|---|---|---|---|---|
| the island, the panel, the card, the menu | yes | yes | yes | identical look |
| the file panel (Downloads/Screenshots/Home) | yes | yes | yes | XDG dirs on Linux, the same two on macOS |
| talking to maddis-os (port 4444) | yes | yes | yes | already BSD sockets underneath |
| **drag a file out** | yes | **no** | **no** | macOS needs NSFilePromise, Linux needs xdg-data-transfer - both are follow-ups; the payload path is already isolated so it can be added |
| clipboard / screenshot | yes | yes | yes | per-OS, behind the same interface |

---

## 4. The work, in four stages (each one ships on its own)

### Stage A - v3.0: the performance fix on Windows, same look  <- **do this first**
This is the part that fixes your machine **today**, with no new files, no new
libraries and no change to how it looks.

| id | work | why | risk |
|---|---|---|---|
| **A1** | A real clock: `QueryPerformanceCounter` -> `dt` (clamped to 50 ms). Every spring and every fade becomes per-second, not per-tick. | F1 - the slow-motion feeling | low (pure maths, and the harness can test it) |
| **A2** | Frame pacing: draw at most one frame per display refresh, skip frames that are late, never queue up a backlog. | F7 | low |
| **A3** | **Damage tracking + true idle**: one "do I need to paint?" answer each frame. When it is no, nothing is drawn, the timer stops, and the island wakes on the mouse hook or on a message from maddis-os. **While dimmed, the pulse freezes** (your decision) - so F6 is gone. | F6, P1, P7 | medium - the idle path is the easiest thing to break (lesson from v2.5.2) |
| **A4** | **Shrink to content + partial upload**: the window is resized to what is actually on screen (small when the panel is closed), and `UpdateLayeredWindow` gets a destination rectangle covering only the part that changed. | F2, P3 | medium - the window size affects the click-through and the hit test |
| **A5** | **Cached text layers**: the panel's text is drawn into its own buffer and only redrawn when the list, the selection, the hovered row, the page, the footer or the geometry changes. Same for the message and the menu. | F3, P4 | low-medium |
| **A6** | **Cheap pixels**: the rounded box is computed per row (a span + a few `sqrtf` only on the corner rows) instead of per pixel; the dot.png is cached as a small bitmap at its current size instead of a bilinear lookup per pixel. | F4 | low |
| **A7** | **Cached card and menu**: the card's pixels are built once, then composited with the fade. | F5 | low |
| **A8** | Folder rescan 2 s -> 5 s, and skipped while the panel is animating. | F8 | none |
| **A10** | **The performance folder and the tracker**: `island/perf/` holds the perf work, `track.sh` measures the island from the outside, `bench.c` measures our own pixel pass, and every v3 change gets a *before* and an *after* report in `island/perf/reports/`. | P9, P10 - and it is how we know any of this worked | none |
| **A9** | **The harness guards the new rules** (like the `ShowWindow` guard): it fails the build if the idle path, the dt clock or the dirty-rect upload are gone. Plus the HUD (P8). | lessons from v2.5.2 | none |

### Where the work lives

All of v3's code goes in **`island/perf/`** (see `island/perf/README.md`): the clock,
the damage tracking, the dirty-rect upload, the cached text, the cheap pixels, the HUD,
and the tracker. The program itself stays in `island/`, and the shells for the three
operating systems go in `island/win/`, `island/mac/` and `island/lin/` in Stage B-D.

**How a change gets measured** (this is the rule for every item in Stage A):

```bash
cd ~/tinyos/island/perf
./track.sh --label before-A4 --save      # before the change
# ...make the change, rebuild, run the island...
./track.sh --label after-A4  --save      # after the change
./track.sh --compare reports/before-A4-*.txt reports/after-A4-*.txt
```

then **paste the block back**, and the number goes into the checklist.

### Stage B - v3.1: the portable core
Extract `core/` out of the Windows code **without changing one pixel of behaviour**:
the rasterizer, the layout, the animation, the damage logic, the panel logic. The
Windows build keeps working from the same sources. The harness grows to cover the
new pure-C parts (so the animation maths is testable without Windows).

### Stage C - v3.2: the macOS shell
`NSWindow` with a transparent background, `ignoresMouseEvents` (the island must
never steal focus), `NSWindowLevel` floating, CoreText for the text, `NSPasteboard`
for the clipboard, `CGWindowListCreateImage` for the screenshot, the same socket.

### Stage D - v3.3: the Linux shell
X11 first: an ARGB visual, `override-redirect`, an input shape for click-through,
`xclip`/`wl-copy` for the clipboard, FreeType for the text, `grim` for the
screenshot. **Wayland** needs `wl-layer-shell` for a proper always-on-top
transparent surface - recommended as **v3.4**, not in v3.3 (XWayland covers the
common case meanwhile).

---

## 5. The checklist

### 5.1 Performance (the point of v3)

- [ ] **P1** Idle: after 10 s away, `island.exe` shows **0.0 % CPU** in Task Manager, and the pill is dimmed and still.
- [ ] **P2** With the panel open, the HUD's "our ms" stays **<= 4.0 ms**.
- [ ] **P3** The HUD's upload rectangle is **<= 500 x 700** with the panel open, and much smaller when it is closed.
- [ ] **P4** The HUD's "text redraws" is **0** while you only move the mouse over the panel.
- [ ] **P5** Open/close the panel while the machine is busy (open a big video): the motion is the **same speed** as when the machine is idle.
- [ ] **P6** The HUD's "worst frame" over 10 s of opening/closing stays **< 16.7 ms**.
- [ ] **P7** Resource Monitor: `island.exe` **<= 1 % CPU** while the panel is open; the system's "DWM" and "Desktop Window Manager" usage **drops** compared with v2.5.2.
- [ ] **P8** The HUD (F3) shows frame ms, our ms, upload rect, text redraws and the idle state, and can be turned off again.
- [ ] **P9** The tracker runs: `cd ~/tinyos/island/perf && ./track.sh` prints a block between `=== island perf report ===` and `=== end ===` - **copy it and paste it back**.
- [ ] **P10** `./track.sh --baseline` answers the real question: *how much of my machine does the island cost?* (it measures with the island, kills it, measures again, starts it again).

### 5.2 Nothing may change (the look and the behaviour)

- [ ] **R1** The pill looks **exactly** like v2.5.2: same size, same rounding, same border, same dot/picture, same pulse (while it is lit).
- [ ] **R2** The panel looks the same: three folders, 13 rows each, the same names, ages and sizes, the same badges, the same separators, the same footer.
- [ ] **R3** The preview card is the same: 300 x 300, the picture inside it, "loading..." while it reads, the same place beside the pointer, the same flip at the screen edge.
- [ ] **R4** The right-click menu is the same: the same items, the same greyed-out ones, the same hairline above Quit.
- [ ] **R5** The dimming is the same: it dims to ~35 % after 3 s away, and lights up when you come back - and now it also **freezes** (no pulse) while dimmed.
- [ ] **R6** The drag-out still works: press a row, move, drop on the Desktop, it is copied there, and nothing is ever moved or deleted.
- [ ] **R7** The screenshot button still works and the island comes back the way it was.
- [ ] **R8** A message from maddis-os still pops the island open and shows the text.
- [ ] **R9** Starting the island twice still leaves exactly one island (the newest one).
- [ ] **R10** The footer still shows the version, and the version now reads **v3.0**.

### 5.3 Windows (v3.0)

- [ ] **W1** The island shows up at startup and says hello (the v2.5.2 bug stays dead).
- [ ] **W2** The island is still on top, still click-through where it is empty, and still does not steal focus.
- [ ] **W3** The mouse wheel still flips the pages even when the island has no focus (the global hook still works).
- [ ] **W4** `make island` still builds in one command, with no new library.
- [ ] **W5** The harness still passes (422 checks + the new ones) and refuses to build if the idle path is broken.
- [ ] **W6** `island.exe` is the same size as before +/- 10 % (a huge jump means something new crept in).

### 5.4 macOS (v3.2)

- [ ] **M1** The island appears at the top of the screen, on top of everything, with no title bar and no task bar entry.
- [ ] **M2** It never steals focus (clicking a file in another app keeps that app in front).
- [ ] **M3** The empty parts are click-through; the pill and the panel take the mouse.
- [ ] **M4** The text looks the same as on Windows (same Inter, same sizes).
- [ ] **M5** The panel lists the same folders (Downloads, Pictures/Screenshots, Home) and the same rows.
- [ ] **M6** The island talks to maddis-os over the same socket (port 4444).

### 5.5 Linux (v3.3)

- [ ] **L1** The island appears, on top, transparent, and never takes focus.
- [ ] **L2** The empty parts are click-through (X11 input shape).
- [ ] **L3** The same folders, the same rows (Downloads, Pictures/Screenshots, Home).
- [ ] **L4** The text looks the same as on Windows.
- [ ] **L5** The idle rule holds here too: 0 % CPU when you are away (measured with `top`).
- [ ] **L6** On Wayland: it runs under XWayland and is documented as "works, but the click-through needs wl-layer-shell" (v3.4).

---

## 6. Traps I already know about (from v2.x)

- **A refactor can delete the one line that makes the app work.** v2.5 lost `ShowWindow`, v2.4 hid the app. So every new rule gets a harness check that fails the build if the rule is gone (A9).
- **Never hide the whole app.** The panel closes; the island stays.
- **Never trust `WM_TIMER` as a clock** (F1/F7) - it is a tick, not a time.
- **Never write a payload into one field and read it from another** (the v2.4 drag bug).
- **Measure on your machine, not on mine** - the HUD exists for that (P8).
- **Don't add a dependency you cannot cross-build** (SDL2, FreeType for mingw) - that is why the shells are hand-written.

---

## 7. What I decided for you (say the word and I change it)

1. **The drag-out stays Windows-only in v3.** macOS (`NSFilePromise`) and Linux
   (`xdg-data-transfer`) are follow-ups; the payload path is isolated so they can
   be added without touching the rest.
2. **The look does not change.** Same Inter, same colors, same sizes, same easing
   *feel* - only the timing becomes correct.
3. **Wayland is v3.4**, not v3.3. XWayland covers it meanwhile.
4. **No new library for the Windows build** - `make island` stays one command.
5. **v3.0 = Windows performance, ships first**, because that is what your machine
   needs tonight. The ports follow with the same core.

---

## 8. The next step

Say **go** and I start **Stage A (v3.0)**: the real clock, the damage tracking, the
idle freeze, the partial upload, the cached text, the cheap pixels, the HUD, and
the harness guards - measured before and after, shipped as a zip with the machine
checklist above, then the ports.
