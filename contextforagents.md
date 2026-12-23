# contextforagents.md - if you are an agent working on this repo, read this first

**Everything below is already settled. Do not re-litigate it, and do not break it.**
This is the short version of what we worked out over many versions: what the repo is, what is
in scope, the rules the island must keep, how to build and test it, and the traps that have
already bitten us once.

If your tool looks for `AGENTS.md` or `CLAUDE.md`, copy this file there - it is the same text.

---

## 1. What is in this repo

| | what it is | where | size |
|---|---|---|---|
| **maddis-os** | a small operating system: a kernel, a file system, a mailbox between two cores, a speed test | `kernel.c` (913 lines) + `arch/` | ~1,200 lines of C + a little assembly |
| **the island** | a frameless Windows pill at the top of your screen: it shows messages from maddis-os, opens a panel of your newest files with a 300 x 300 preview card, lets you **drag a file out** of the panel, and **dims** when you leave it (but never vanishes) | `island/` (11 source files + fonts + tests) | ~2,750 lines of C |

maddis-os is a normal C program (`maddis.exe` on Windows, `./maddis` on Linux). It listens on
`localhost:4444` and the island connects to it. In maddis-os, `notify hello there` makes the island
show a message.

**There is no VM.** The user archived it on 2026-12-22 (`archive/vm`: QEMU, RISC-V, x86, `race/`).
Do not use it, build it or bring it back unless they ask.

The island is a **Windows** program (built from Ubuntu with mingw-w64).

**Since 2026-12-23 the main thing is `foundation/`**: the maddis directory, a command used from the normal
Ubuntu terminal. The user asked for the logo to be decoration only and for their own terminal to be used, so
do not build another prompt. `kernel.c` is the old prompt: keep it working, do not grow it.

- `foundation/core/` is installed to `~/maddis/core` by `foundation/install.sh`, which must never touch
  `apps/`, `guests/`, `allowed/` or `files/`.
- **The folder decides the trust**: `apps/` = the user's own, `guests/` = always sandboxed. Never add another way.
- **Fail closed.** If a lock can't be put on, the guest does not run.
- **Never trust the mailbox.** Copy a note out, then check it. Keep our own counts (`run.c`).
- Allowing a new system call in `lock_forever()` needs a new attack in `core/tests/` and a line in `cmd_check()`.
  Check that the attack gets through with the lock off: one of them was once a dud (gcc removed its loop).
- **Neon blue means "you are in maddis"** (`core/shell.sh`): only inside the directory. Color the user's own prompt,
  never replace it.
- `make check` must say "the sandbox holds" before anything is handed over.
- Messages reach the island with `island.exe --notify "text"` (`WM_COPYDATA`), not over port 4444.

---

## 2. Scope - what to touch, what to leave alone

1. **The island only, unless the user asks for more.** The OS (maddis-os), the launchers in
   `windows/` and the socket protocol are out of scope by default. Most tasks are island work.
2. **The OS is plain C only now.** RISC-V, x86 and `race/` are in `archive/vm`. Leave them there.
3. **Plain C only.** No C++, no frameworks, no libraries. The island links against Windows only
   (`gdi32`, `ws2_32`, `gdiplus`, `shell32`, `ole32`).
4. **maddis-os's own behaviour is a separate product.** Do not "improve" the OS while doing island
   work.

---

## 3. How to work here (the user's rules)

- **Write the plan first.** On any feature work, produce a checklist/plan *before* writing code,
  and let the user see it. They will ask for it if you skip it.
- **One command per hand-off.** When you ship a version, the reply must contain **ONE**
  copy-pasteable command that kills the running program, moves the files over and runs them.
  No multi-step walkthrough.
- **Zip naming:** `<project>-v<version>-<YYYY-MM-DD>_<HHMM>.zip`. Never ship `.git`.
- **Never delete anything permanently.** `Del` moves to the Recycle Bin and there is no
  permanent-delete path.
- **No credentials** are ever sent, printed or committed. Sandbox writes stay under `/workspace`.
- Say plainly what you could not verify. There is no Windows in the sandbox: pixels, the
  clipboard, the Recycle Bin, the screenshot capture and focus behaviour can only be checked by
  the user.

---

## 4. The island's promises (behaviour that must not change)

- The file list **never scrolls**. The mouse wheel (no click needed), the `<` `>` arrows in a
  section header, and `PageDown` / `PageUp` / `Left` / `Right` all flip **whole pages**.
- The **preview card** is 300 x 300, sits to the **right** of the pointer **18 px** away, flips to
  the **left** at the screen edge, appears after a **120 ms** dwell, and shows a video as a **still
  frame** only.
- **Right-click opens the menu and must never close the island.** `Esc` closes the menu, then
  clears the selection, then closes the island.
- **Click selects, double-click opens.** `Ctrl`+click toggles, `Shift`+click takes a range,
  `Ctrl+A` takes the page.
- `Ctrl+C` / `Ctrl+X` / `Ctrl+V` work with the clipboard in Explorer's own format; a picture on
  the clipboard is saved as `pasted.png`. `Del` goes to the Recycle Bin.
- The **camera button** next to your picture in the pill takes a screenshot of the whole screen and
  saves `Screenshot (N).png` in your Screenshots folder (first free N, never overwriting).
- Dragging files from Explorer onto a section **copies** them in. Nothing is ever overwritten.
- **Press a file row and move: the file lifts off and follows the cursor** (v2.4). It is a real Windows
  drag, so you can drop it on the Desktop, into a folder in Explorer, into a chat app. It always carries
  **exactly the one file under the pointer** - never the selection - and it can only ever **copy**.
- **The island stays, and dims** (v2.5). It is on screen from the moment the program starts; after
  **3 seconds** with the pointer away it eases down to about a third, and it lights up again when you
  come back (or when the pointer rests in the **top 12 px, in the middle 560 px**). It **never** vanishes:
  a program that disappears looks like a program that crashed. The file panel still closes when you
  move away, exactly as before.
- The text is **Inter** (shipped in `island/fonts/`); ASCII art and `.txt` previews use
  **Consolas**.
- The dot is green when the island is connected to maddis-os, grey when it is waiting.

---

## 5. Build and test

```bash
# the island only (a Windows binary, built from Ubuntu)
make island
# or straight:
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -std=c17 -s \
  island/island.c island/panel.c island/actions.c island/preview.c island/pvstate.c \
  island/menu.c island/draw.c island/oledrag.c island/gesture.c -o island/island.exe \
  -mwindows -lgdi32 -lws2_32 -lgdiplus -lshell32 -lole32

# the OS
make               # -> ./maddis          (Linux; on a Mac see README)
make host-win      # -> maddis.exe
make windows       # the OS + the island, copied to /mnt/c/maddis
```

**The island's logic tests run on Linux** (no Windows needed) and compile the **real** source
files:

```bash
cd island/tests && ./run.sh        # -> all 425 checks passed
```

`island/tests/extend.py` regenerates `test.c` from the real `panel.c`, `preview.c` and
`island.h`, and `pvstate.c` and `gesture.c` are compiled as their own translation units - not
copies. If you change a rule in the island, add a check for it there. The generated `test.c` and the
`test` binary are build leftovers and are ignored by git.

---

## 6. The map of the island

| file | what it owns |
|---|---|
| `island/island.h` | the shared vocabulary: constants, types, the palette, the externs |
| `island/island.c` | the app: the window, the 60 fps loop, the cable to maddis-os, the fonts, the hover logic |
| `island/panel.c` | the file list: scanning the three folders, paging, the selection, the hit-testing |
| `island/actions.c` | what you can do to a file: open, copy, cut, paste, delete, screenshot |
| `island/preview.c` | the preview card: the cache, the worker thread, the decoders (GDI+, shell thumbnail, text) |
| `island/pvstate.c/.h` | **the hand-off between the worker thread and the UI - pure C, no Windows** |
| `island/menu.c` | the right-click menu: what is in it, what is greyed out |
| `island/draw.c` | every pixel: the rounded box, the panel words, the card, the menu |
| `island/gesture.c` / `island/gesture.h` | **the drag gesture and the island's open/close rules - pure C, no Windows** |
| `island/oledrag.c` | dragging a file OUT, with the shell's own file object and drag picture |
| `island/ARCHITECTURE.md` | how the pieces fit together, and what is honestly messy |
| `island/fonts/` | Inter (Regular / Medium / SemiBold) + its OFL licence |
| `island/tests/` | the Linux harness: `extend.py` (rebuilds `test.c` from the real sources) and `run.sh` |

The OS side: `kernel.c` (everything the OS does) and `arch/host/` (everything borrowed from
Windows, Linux or Mac).

---

## 7. The traps - things that have already bitten us

Each of these cost a version. They are all still true.

1. **Words are drawn AFTER the panel's pixel pass.** In `draw_frame()` the canvas is wiped, then
   Windows writes the text into it, then a per-pixel pass composites the box, the card and the
   menu. Anything drawn *before* that pass is erased. (This is why the right-click menu never
   showed in v2.1.)
2. **Never use `DT_NOCLIP`.** The footer text overflowed its box and stayed on the screen
   forever - the "ghost smear" in v2.0.
3. **The wipe must cover the last frame's columns too**, not just this frame's, or text smears.
   There is a 24 px margin for exactly this reason.
4. **`WM_MOUSEWHEEL` goes to the focused window**, not to the one under the mouse. The island
   installs a `WH_MOUSE_LL` hook (`app_wheel_hook`) to catch the wheel over itself. Removing
   that hook breaks the wheel.
5. **GDI+ and COM are per thread.** Any thread that calls GDI+ must call `GdiplusStartup()`
   itself; any thread that calls `SHCreateItemFromParsingName()` must call `CoInitializeEx()`
   itself. The UI thread's startup does not cover the worker.
6. **`FOLDERID_*` do not link under MinGW.** The known-folder IDs are written out as local
   constants in `island.c` (`id_downloads`, `id_screenshots`, `id_profile`).
7. **No GUID library.** `IID_IShellItemImageFactory` is a local constant in `preview.c`. Do not
   add `-luuid`.
8. **The preview hand-off.** Collect what finished **before** you ask for anything, and asking
   must never clear a finished result. That exact ordering bug is what killed the preview card in
   v2.2 (and made the "performance boost" a busy loop that re-decoded the same file forever).
   The rules live in `pvstate.c`; read it before touching `preview.c` or the preview block in
   `island.c`.
9. **The cache slot that is on screen is never recycled**, and a result whose generation is stale
   is dropped - otherwise a late picture lands on the wrong file.
10. **`preview_kind_of()` matches the extension**, so `my.txt.bak` is not a text file.
11. **The drag runs on the UI thread** (`oledrag_run`), the thread the mouse belongs to. It blocks until the
    drop, but Windows keeps delivering `WM_TIMER`, and that keeps the island moving (`TIMER_DRAG`).
12. **A drop source must answer `DRAGDROP_S_DROP` when the button comes up.** Before v3.2 it never did, so
    no file was ever dropped.
13. **The file object is the shell's own** (`BHID_DataObject`). Do not write one by hand again.
14. **The island never hides.** v2.4 hid it and the user was right to call that broken. The pill is
    always on screen; it only dims (island_bright multiplies the alpha of every pixel it draws). The
    **panel** closing on hover-out is the useful half of that idea, and it was already there in v2.3.
15. **near and far are Windows macros** (they expand to nothing). Do not use them as variable names.
16. **The window has to be SHOWN.** v2.5 dropped the `ShowWindow()` call at startup and the
    island ran, drew every frame, and was never seen. `island/tests/extend.py` now refuses to build if
    `island.c` has no `ShowWindow(win, SW_SHOWNOACTIVATE)` in it.
17. **The main loop draws, not the timer.** `pace_wait()` waits for the screen refresh (`DwmFlush`), with a
    precise timer as the fallback. `WM_TIMER` is only the heartbeat while asleep, in a drag or in a dialog.
18. **The window moves and resizes; the canvas does not.** Never use a message's own x/y or `ScreenToClient`.
    Use `app_msg_point()`, or screen pixels minus `win_x`/`win_y`. (v3.0 got this wrong.)
19. **Anything new that shows on screen** must be in `Look` (`draw.c`) or call `app_content_changed()`,
    or it will not appear until something else changes.
20. **The mouse hook does nothing but look at the wheel.** The whole PC's mouse waits for it. Never add
    drawing, files or locks to that thread.

**And about the environment:**

- A running `island.exe` locks the copy: `cp: cannot create regular file '/mnt/c/maddis/island.exe':
  Permission denied`. Always `taskkill.exe /F /IM island.exe` first - and it fails *silently*,
  so you can ship a version and never install it.
- `make` may warn `Clock skew detected` (the zips carry UTC timestamps, the local clock is
  about 7 h behind). Harmless; `touch` the extracted files to silence it.
- The mingw toolchain sometimes disappears from the sandbox:
  `apt-get update && apt-get install -y gcc-mingw-w64-x86-64`.

---

## 8. Where we are now

- **The island is at v3.3** (the panel footer shows the version). v3.0 was never released: its smaller
  window broke every click. v3.2 was run and measured under Wine (see `CHECKLIST.md`), drag-out included.
- **v2.5.2 is not verified on Windows yet.** The sandbox can prove the logic (422 checks) and
  that it builds clean, but the drag itself, the drag image, the fade and the focus are the
  user's to check. The list is `CHECKLIST.md` (N1-N12).
- **The island is always on screen** (v2.5). It dims to a third after 3 seconds with the pointer
  away, and lights up again when you come back or when the pointer rests in the top 12 px in the
  middle 560 px. It says hello when it starts, so it is never just "not there".
- **v2.3's preview fix is still not verified on Windows either.** The sandbox can prove the logic
  (plus a replay of the exact race that broke v2.2), but the pixels, the worker's feel, the
  clipboard, the Recycle Bin, the screenshot and the focus are the user's to check.
- The OS runs as a plain C program on Windows and Linux. The VM version is archived.
- Open ideas, in the order they were mentioned:
  1. `island_core.c` (pure C) + `island_win32.c` (platform layer), so a Linux or macOS island
     is a second platform file rather than a second program.
  2. GDI+'s async decoders, so leaving a file really interrupts the decode instead of being
     noticed between stages.
  3. The preview cache copies 365 KB per picture; it is one copy per file today, so it does not
     matter yet.

---

## 9. The island's history

| version | what it was |
|---|---|
| v0.4 | the pill, the file panel, hover to open |
| v1.0 | the 300 x 300 preview card, shadcn dark theme |
| v1.1 | black theme, Inter, click to select / double-click to open, clipboard, Recycle Bin |
| v2.0 | the right-click menu, the ghost-text and wheel fixes, `Ctrl+C` of a picture |
| v2.1 | the menu drawn properly, the card beside the pointer, Quit in the menu |
| v2.2 | the split into files, the preview moved to a background thread - **and the preview broke** |
| **v2.3** | **the preview card is back, one worker thread, one decode per file, the card shows its name while it loads** |
| **v2.4** | **drag a file out of the island (OLE, copy only), and the island fades away when you leave it** |
| **v2.4.1** | the island says hello when it starts, so it is never just "not there" |
| **v2.5** | **the island stays and dims instead of vanishing** - the user called v2.4's hiding broken |
| **v2.5.1** | **starting it again replaces the running one** - the old copy used to leave quietly and the island looked dead |
| **v2.5.2** | **the window is shown at startup** - v2.5 ran and drew into a window nobody could see |
| **v3.0** | **the island stops eating the CPU** - real clock, dirty-rect upload, idle sleep, F3 HUD (never released: clicks were broken) |
| **v3.1** | **clicks fixed, a frame is only drawn when it would look different, the mouse hook has its own thread** |
| **v3.2** | **one frame per screen refresh, the drag is Explorer's own and really drops, CPU and memory in the pill** |
| **v3.3** | **`--notify` from any terminal; `&` shows in names and messages** |

---

## 10. The performance work (v3)

**`island/perf/`** is where v3 lives: the clock, the damage tracking, the dirty-rect upload,
the cached text, the cheap pixels, the HUD - plus the tools:

- **`island/perf/track.sh`** - the performance tracker. Run it in WSL:
  `cd ~/tinyos/island/perf && ./track.sh` prints one plain block between
  `=== island perf report ===` and `=== end ===` that the user copies back.
  `--save` writes it into `island/perf/reports/`, `--baseline` measures with and
  without the island (what does it cost my machine?), `--compare a.txt b.txt` diffs
  two reports. It uses `tasklist.exe` by absolute path (never by PATH) and PowerShell
  only for the thread/handle count.
- **`island/perf/bench.c`** - the pixel pass from `draw.c` on its own, so our own
  drawing cost can be measured without Windows (this is where 4.25 ms/frame came from).

The rules for that folder: plain C, **no new runtime dependency** (SDL2/FreeType for
mingw are not in the Ubuntu repos, so `make island` would stop being one command),
nothing may change how the island looks, and every new rule gets a harness check that
fails the build if the rule is gone.

**The plan is `PLAN-v3.md`** (repo root). It has the measured diagnosis (a fake clock,
a 4.35 MB per-pixel-alpha upload every frame, all the text re-rendered every frame, a
sqrtf per pixel, and a pulse that never lets the island idle), the targets (P1-P10),
the four stages (A = v3.0 Windows performance, B = the portable core, C = macOS,
D = Linux/X11) and the checklists. The user's three answers that shaped it: *best and
performant and cross platform for Apple and Linux too*, *freeze the pulse while dimmed*,
and the symptom is *the whole machine lags*.

---

## 11. The plans

The working copy keeps the plan for every version: `PLAN-v1.md`, `PLAN-v1.1.md`,
`PLAN-v2.1.md`, `PLAN-v2.2.md`, `PLAN-v2.2-split.md`, `PLAN-v2.3.md`. `PLAN-v2.3.md` is the
most recent and the best worked example of the format: the diagnosis, the measurable targets
(P1-P5), the design, and checklists for the code, the tests and the user's own machine.

The version zips ship only `island/` + `Makefile` + `README.md` + `CHECKLIST.md` - never
`.git`, never the OS binaries.
