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
| **the island** | a frameless Windows pill at the top of your screen: it shows messages from maddis-os, and on hover it opens a panel of your newest files with a 300 x 300 preview card | `island/` (9 source files + fonts + tests) | ~2,100 lines of C |

They talk to each other over a serial port. maddis-os runs inside QEMU; its second serial port
(COM2) is exposed on `localhost:4444`; the island is the TCP client on that port. In maddis-os,
`notify hello there` makes the island show a message.

The island is a **Windows** program (built from Ubuntu with mingw-w64). `maddis.exe` is the OS
running in hosted mode, as a normal program.

---

## 2. Scope - what to touch, what to leave alone

1. **The island only, unless the user asks for more.** The OS (maddis-os), the launchers in
   `windows/` and the socket protocol are out of scope by default. Most tasks are island work.
2. **The OS reshape is parked, not approved.** The idea of retiring the RISC-V target and keeping
   only `x86_64` + hosted + `race/` has been discussed but **never approved**. Do not start it.
   If it comes up, write the plan and ask.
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
  island/menu.c island/draw.c -o island/island.exe \
  -mwindows -lgdi32 -lws2_32 -lgdiplus -lshell32 -lole32

# the OS
make host          # -> ./maddis          (Linux / Mac / Windows, no QEMU)
make x86           # -> kernel-x86.elf
make windows       # the OS + the island, copied to /mnt/c/maddis
```

**The island's logic tests run on Linux** (no Windows needed) and compile the **real** source
files:

```bash
cd island/tests && ./run.sh        # -> all 368 checks passed
```

`island/tests/extend.py` regenerates `test.c` from the real `panel.c`, `preview.c` and
`island.h`, and `pvstate.c` is compiled as its own translation unit - not a copy. If you change
a rule in the island, add a check for it there. The generated `test.c` and the `test` binary
are build leftovers and are ignored by git.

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
| `island/ARCHITECTURE.md` | how the pieces fit together, and what is honestly messy |
| `island/fonts/` | Inter (Regular / Medium / SemiBold) + its OFL licence |
| `island/tests/` | the Linux harness: `extend.py` (rebuilds `test.c` from the real sources) and `run.sh` |

The OS side: `kernel.c` (everything the OS does), `arch/riscv/` and `arch/x86/` (the per-chip
parts: `start.S` + `kernel.ld` + `arch.h`), `arch/host/` (hosted mode: everything borrowed
from the real OS), `race/` (the same speed test, run on a real Linux kernel).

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

- **The island is at v2.3** (the panel footer shows the version). Its files are in the user's
  `~/tinyos/island/`.
- **v2.3's preview fix is not verified on Windows yet.** The sandbox can prove the logic (368
  checks, plus a replay of the exact race that broke v2.2), but the pixels, the worker's feel,
  the clipboard, the Recycle Bin, the screenshot and the focus are the user's to check. The list
  is `CHECKLIST.md` (C1-C12).
- The OS works in RISC-V, x86_64 and hosted mode. The `race/` speed test runs on a real Linux
  kernel.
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

---

## 10. The plans

The working copy keeps the plan for every version: `PLAN-v1.md`, `PLAN-v1.1.md`,
`PLAN-v2.1.md`, `PLAN-v2.2.md`, `PLAN-v2.2-split.md`, `PLAN-v2.3.md`. `PLAN-v2.3.md` is the
most recent and the best worked example of the format: the diagnosis, the measurable targets
(P1-P5), the design, and checklists for the code, the tests and the user's own machine.

The version zips ship only `island/` + `Makefile` + `README.md` + `CHECKLIST.md` - never
`.git`, never the OS binaries.
