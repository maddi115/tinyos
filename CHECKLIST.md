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

- **Builds clean** with `-Wall -Wextra` and as strict `-std=c17`; `island.exe` is 93,696 bytes, and
  it builds clean from a clean extract of this zip.
- **421 checks pass** - the new ones cover the drag gesture (a click stays a click, 4 px is not a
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
- [ ] **N11** The footer shows `v2.5.2`.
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
