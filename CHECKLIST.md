# island v2.3 - the preview card is back, and the background decode actually pays off

**Version: island v2.3** (the panel footer shows `v2.3`).

In this zip: `island/island.h`, `island/island.c`, `island/panel.c`, `island/actions.c`,
`island/preview.c`, `island/pvstate.c`, `island/pvstate.h`, `island/menu.c`, `island/draw.c`,
`island/ARCHITECTURE.md`, `island/fonts/` (Inter + its licence), `Makefile`, `README.md`, `CHECKLIST.md`.
maddis-os is untouched - only the island changed.

## What you reported, and what was actually wrong

| You reported | What was really happening | What v2.3 does |
|---|---|---|
| The preview card is gone | The UI asked for a picture **before** it collected the one that had just finished. Asking cleared the "it is ready" flag, so every finished picture was thrown away - and the same file was decoded again straight away. The card could never have appeared. | The UI **collects first and asks second**, and asking can no longer clear a finished result. |
| There is no performance boost | Because of that, the worker never settled: it re-read the same 19 MB PNG in a loop, several times a second, creating and destroying a thread each time. It was a busy loop, not a speed-up. | One decode per file, on **one long-lived worker thread**. Resting on a file for ten seconds decodes it once. |
| (found while fixing the above) | The worker thread never started **GDI+** or **COM**. Windows starts both *per thread*, so on that thread every picture and every video frame failed to load - even if the result had been kept. | The worker starts GDI+ and COM for itself, and shuts them down when it stops. |
| (found while fixing the above) | The state shared by the two threads (the flag, the path, the 365 KB picture) had **no lock at all**. | Everything both threads touch is under one critical section, and the picture and the flag that says it is there always move together. |
| A missing card reads as "the feature is broken" | Nothing was drawn while the file was being read. | The card appears **at once** with the file's name and "loading…". The picture replaces it when it lands. A file that cannot be read says so. |

## The rules live in one file now

`island/pvstate.c` (with `island/pvstate.h`) is the hand-off between the worker and the UI, written as
plain C with **no Windows in it at all**. That is the point: the Linux harness compiles *that exact file*,
so the part that broke in v2.2 is now something the tests actually touch.

| rule | what it guarantees |
|---|---|
| `pv_request()` never clears a finished result | asking can never throw a picture away |
| `pv_request()` for a file that is already being read does nothing | one file = one job |
| `pv_finish()` drops a result whose generation is stale | a late picture never lands on the wrong file |
| `pv_wants()` is checked between the stages of a decode | moving the mouse away stops the work |
| `pv_collect()` gives a result away exactly once | nothing is collected twice, nothing is lost |
| the cache never recycles the picture on screen | the card always shows the file it belongs to |

## What I checked here

- **Builds clean** with `-Wall -Wextra` (no warnings) and as strict `-std=c17`; `island.exe` is 86,528 bytes.
- **368 checks pass** (up from 333) against the real source files - `panel.c`, `preview.c` and now
  `pvstate.c` itself. The new ones are the five checks v2.2 did not have: a finished result survives the
  request that started it, one job per file, a stale result is dropped, the picture on screen is never
  thrown away, and a cancelled job stops before it writes its result.
- **Replayed the exact race that killed v2.2** against the real `pvstate.c`:
  - v2.2: `decodes=4  results collected=0  card ever shown=NO`
  - v2.3: `decodes=1  results collected=1  card ever shown=yes` (and `decodes=2` when the mouse moves to
    another file mid-decode - the first decode is cancelled, not repeated).

## What I could not check

There is no Windows in my sandbox. The card's pixels, the worker's feel, the clipboard, the Recycle Bin,
the screenshot capture and the focus behaviour are all untested.

## Please check this on your machine

- [ ] **C1** Install with the one-line command. It starts with `taskkill.exe /F /IM island.exe` - if the
      old island is still running, the copy to `C:\maddis` fails with *Permission denied* and you keep the
      old version.
- [ ] **C2** Hover the pill → the panel opens with the three folders, 13 rows each.
- [ ] **C3** Rest on a **.png** in Screenshots → the card appears **with the name and "loading…"**, then the
      picture lands in it.
- [ ] **C4** Rest on a **.mp4** → the video still frame appears (the shell's own thumbnail).
- [ ] **C5** Rest on a **.txt** → the first lines appear.
- [ ] **C6** While the card is loading a big screenshot, the pill and panel stay smooth - no stutter.
- [ ] **C7** Leave the pointer on the same file for 10 s → the picture appears **once** and stays. Task
      manager must not show repeated disk reads.
- [ ] **C8** Move from a big screenshot to another row → the old decode stops; no queue of pending reads.
- [ ] **C9** The card sits to the **right** of the pointer, 18 px away, and flips left at the screen edge.
- [ ] **C10** Right-click still opens the menu and does **not** close the island.
- [ ] **C11** Wheel / arrows still flip pages; click = select, double-click = open.
- [ ] **C12** The footer shows **v2.3**.
