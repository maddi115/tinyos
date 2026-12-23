# the maddis directory + island v3.3

## Please check on your machine

- [ ] `maddis check` says "the sandbox holds". (Checked on plain Linux as a normal user, not inside Windows.)
- [ ] `maddis notify hello` pops up on the island. (Checked under Wine, not from Ubuntu into Windows.)
- [ ] `start-maddis.bat` opens the island and an Ubuntu terminal with the logo.

---

# island v3.2 - smooth, with real dragging

| | before (v3.1) | now |
|---|---|---|
| **Opening** | up to 1,003 px in one frame, so it looked like a jump | 149 px at most, with the words uncovered as it grows |
| **Timing** | a Windows timer | one frame per screen refresh, about 60 a second |
| **Dragging out** | started, but could never drop | drops (5 of 5 under Wine), and the island closes as soon as you leave it |
| **CPU and memory** | - | top right of the open island |

Under Wine 7% of the frames were still late. That machine has no real screen to follow, so check this one by eye.

## Please check on your machine

- [ ] Opening and closing look smooth.
- [ ] Hold a file, leave the island (it closes), let go on the Desktop: a copy appears.
- [ ] The CPU number is close to what Task Manager says.
- [ ] The camera button still saves a screenshot.

---

# island v3.1 - v3.0's idea, with its bugs fixed and measured

**Version: island v3.1** (the panel footer shows `v3.1`).

v3.0 was never run on a screen before. Running it (under Wine) showed that its smaller window broke the
mouse: clicks, the page arrows and the right-click menu all landed in the wrong place.

| | what was wrong | now |
|---|---|---|
| **1** | Clicks were read in window pixels while the window moved (v3.0) | read in screen pixels (`app_msg_point`) |
| **2** | After one preview the island never slept again (v3.0) | it sleeps |
| **3** | The panel was fully redrawn on every tick while open, and all text rewritten | a frame is drawn only if it would look different (`Look` in `draw.c`); the words have their own layer; the pulse redraws only the pill |
| **4** | The global mouse hook sat on the drawing thread, so every program's mouse waited for the island | it has its own thread, and is only installed while the panel or menu is open |
| **5** | `GetTickCount64` only moves every ~16 ms, so motion was uneven | `QueryPerformanceCounter` |
| **6** | The newest file was listed twice, and a folder with 256+ files wrote past its list | fixed in `panel_add_entry` |
| **7** | The preview picture showed through the right-click menu | the menu gets clean paper, and the card fades out |
| **8** | `bench.c` printed CPU use 10x too high | fixed |

CPU, as % of one core, under Wine on a 2-core cloud machine (your PC's numbers will differ):

| | v2.5.2 | v3.0 | v3.1 |
|---|---|---|---|
| idle | 46% | 0.5% | **0.3%** |
| panel open, mouse still | 73% | 50% | **5%** |
| picture preview showing | 79% | 54% | **15%** |
| sweeping over files | 97% | 70% | **50%** |
| idle after a preview | 46% | 7% | **0.2%** |

## Please check on your machine (not checked here: real Windows)

- [ ] The footer says `v3.1`, and the PC feels normal with the island running.
- [ ] Drag a file out to the Desktop. Drop a file from Explorer onto a section.
- [ ] The camera button still saves a screenshot.

---

# island v3.0 - the same island, but it stops eating your CPU

**Version: island v3.0** (the panel footer shows `v3.0`).

Nothing about the look changed. The island still dims to 35 %, still takes over when a new one
starts, still drags a file out. What changed is what it does *between* those things: v2.5.2 drew
sixty frames a second, every second, for ever - a whole core of your CPU and a constant stream of
pixels into the screen. v3.0 draws only when something actually changes.

## What is new in v3.0

| | what | how it works |
|---|---|---|
| **P1** | **Real time.** | The island ran on a fake clock (it added exactly 0.016 s per frame), so the motion was different on a 30 Hz and a 144 Hz screen. It now reads the real clock (`GetTickCount64`) and every spring and fade is scaled by the real elapsed time. At 60 Hz it looks exactly like v2.5.2. |
| **P2** | **It sleeps.** | When the island is still - no panel, no menu, no drag, no message, all the springs settled - it stops drawing and slows its own timer from 16 ms to 120 ms. |
| **P3** | **Only the dirty part goes to Windows.** | v2.5.2 uploaded the whole 1080 x 1056 layered window every frame (about 4.35 MB, about 261 MB/s). v3.0 uploads only the rectangle that changed. |
| **P4** | **The pulse freezes.** | The blinking dot used to keep the island awake for ever. It now only moves while the island is lit. |
| **P5** | **The text is drawn once.** | The file rows used to be re-typeset 60 times a second. They are only re-drawn when the list, the selection or the message changes. |
| **P6** | **F3 = the debug HUD.** | Press F3: the island shows its own fps, draw ms, upload ms, uploaded KB and skipped frames. The same line is written once a second to `C:\maddis\island-frames.txt`, so the tracker in WSL can read what the island is really doing. (With the HUD on, the island deliberately keeps drawing - that is how you watch it sleep.) |

## Please check this on your machine (v3.0)

- [ ] **V1** The footer shows `v3.0`.
- [ ] **V2** Press **F3** -> the numbers appear in the top-left corner of the island. Press it again -> they are gone.
- [ ] **V3** Open `C:\maddis\island-frames.txt` while the island sits there doing nothing: `fps` is around **8** (it is asleep) and `skipped` goes up.
- [ ] **V4** Hover the pill so the panel opens: `fps` is around **60**, `draw_ms` is under **4**, `upload_kb` is far smaller than it used to be.
- [ ] **V5** The island must feel **smooth** - the dim, the fade and the take-over look exactly like before (the motion is now frame-rate independent, so it is right on 30, 60 and 144 Hz).
- [ ] **V6** The machine must stop lagging. Check it with the tracker:
      `cd ~/tinyos/island/perf && ./track.sh --live` (and read `reports/last.txt` afterwards).
- [ ] **V7** Everything from v2.5.2 still works: the 35 % dim after 3 s, the newest island takes over, the drag-out still carries the file.

## What I checked here

- **Builds clean** with `-Wall -Wextra -std=c17` - not one warning.
- **422 checks pass**, and the harness now refuses to build if the v3 rules are undone (the fake
  clock comes back, the pulse starts waking the island up again, the upload stops being limited to
  the changed part, the sleep disappears).
- `island.exe` is 101,376 bytes and the version string inside it is `3.0`.

## What I could not check

There is no Windows in my sandbox. **The dirty-rect upload, the idle sleep and the HUD are untested
on a real screen.** The first real measurement is yours.

---

# island v2.5.2 - the island stays, and you can drag a file out

**Version: island v2.5.2** (the panel footer shows `v2.5.2`).

In this zip: `island/island.h`, `island/island.c`, `island/panel.c`, `island/actions.c`,
`island/preview.c`, `island/pvstate.c`, `island/pvstate.h`, `island/menu.c`, `island/draw.c`,
`island/gesture.c`, `island/gesture.h`, `island/oledrag.c`, `island/ARCHITECTURE.md`,
`island/fonts/` (Inter + its licence), `island/tests/`, `Makefile`, `README.md`, `CHECKLIST.md`,
`contextforagents.md`, `PLAN-v2.4.md`, `PLAN-v2.5.md`.
maddis-os is untouched - only the island changed.

## What is new in v2.5.2

**The island is actually shown.** v2.5 lost the `ShowWindow()` call at startup (the tick used to show
the window when it faded in), so the program ran, drew sixty frames a second, and nobody ever saw a
thing. The harness now refuses to build if `island.c` has no `ShowWindow(win, SW_SHOWNOACTIVATE)` in it.

## What is new in v2.5.1

**Starting the island again now replaces the running one** instead of quietly giving up. The old
island is asked to close, and this one waits for it to go before it starts. That was the reason the
program looked like it never started: the previous copy was still running in the background
(invisible, because v2.4.1 hides itself), and every new copy left at the mutex.

## What is new in v2.5

**The island no longer disappears.** v2.4 hid the whole thing when you moved away, which made the
program look dead. Now:

| | what | how it works |
|---|---|---|
| | **The pill stays on screen, always.** | The island never hides and its window is never hidden. |
| | **It dims to about a third** when you are not using it, and lights up again when you come back. | After **3 seconds** with the pointer away it eases down to 35 %. Move the pointer near it, or rest it in the hotspot at the top of the screen, and it eases back to full. |
| | **The panel still closes** when you move away, as it always did. | That is the part that was always useful: the file list gets out of your way. |
| | **The "come back" zone is unchanged**: the top 12 px of the screen, in the middle 560 px. | Same as before - you did not ask for that to change, so it did not. |

## What was new in v2.4 (still here)

| | what | how it works |
|---|---|---|
| **A** | **Drag a file out of the island.** Press a file row in the panel, move the pointer, and the file lifts off and follows the cursor. Drop it on the Desktop, into a folder in Explorer, into a chat app. | a real Windows OLE drag (the same `CF_HDROP` format Explorer hands over). It runs on **its own thread**, so the island keeps animating while you carry the file. The file's own icon follows the cursor. |
| | Three rules that were decided before the code was written | it carries **exactly the one file under the pointer** (never the selection), it can only **copy**, and the island can never be lost. |

## What I checked here

- **Builds clean** with `-Wall -Wextra` and as strict `-std=c17`; `island.exe` is 94,208 bytes, and
  it builds clean from a clean extract of this zip.
- **422 checks pass** - the new ones cover the drag gesture (a click stays a click, 4 px is not a
  drag, 5 px is), the payload (one file, never the selection), the hotspot's exact geometry, the
  3-second idle before the island dims, and the rule that a drag, a menu or a message keeps it lit.
- The new rules are compiled **as the real files** (`gesture.c` is a translation unit of the test, not
  a copy), the same way `pvstate.c` is.
- **An independent review found a real bug before shipping** - the path was written into the wrong
  field, so every drop would have carried an empty file name. It is fixed, and four other hardening
  changes came out of the same review (the drag image's lifetime, the alpha of the icon, the exit
  path, and a second drag never starting).

## What I could not check

There is no Windows in my sandbox. **The drag itself, the drag image, the dimming and the focus
behaviour are untested.** They are yours to check.

---

## Please check this on your machine

- [ ] **N1** The island is on screen when the program starts, and it says hello.
- [ ] **N2** Moving the pointer off the island closes the **panel**, smoothly, and the selection stays.
- [ ] **N3** The **pill** is still there afterwards - dimmed, but never vanished.
- [ ] **N4** Move the pointer back near the top of the screen: the island lights up and the panel
      opens when you reach the pill.
- [ ] **N5** You never have to aim for a 120 px box to get the island back.
- [ ] **N6** The preview card still appears and still disappears correctly.
- [ ] **N7** The right-click menu still opens and closes.
- [ ] **N8** The drag-out still works: press, move, drop on the Desktop, it is copied there.
- [ ] **N9** A message from maddis-os still wakes the island and shows the message (lit, not dim).
- [ ] **N10** The camera button still takes a screenshot and the island comes back the way it was.
- [ ] **N11** The footer shows `v3.0`.
- [ ] **N12** Nothing is ever moved or deleted by a drop.
- [ ] **N13** Start the island twice: the **new** one replaces the old one - there is only ever one
      island, and it is the newest one. (Before this, the new copy left quietly at the mutex while
      the old, invisible one kept running - which looked exactly like a program that never started.)

## And the rest of it (the same as v2.3)

- [ ] **C2** Hover the pill -> the panel opens with the three folders, 13 rows each.
- [ ] **C3** Rest on a **.png** in Screenshots -> the card appears with the name and "loading…", then the
      picture lands in it.
- [ ] **C4** Rest on a **.mp4** -> the video still frame appears.
- [ ] **C5** Rest on a **.txt** -> the first lines appear.
- [ ] **C7** Leave the pointer on the same file for 10 s -> the picture appears **once** and stays.
- [ ] **C9** The card sits to the **right** of the pointer, 18 px away, and flips left at the screen edge.
- [ ] **C10** Right-click still opens the menu and does **not** close the island.
- [ ] **C11** Wheel / arrows still flip pages; click = select, double-click = open.
- [ ] **C12** Dragging files from Explorer onto a section still copies them in.
