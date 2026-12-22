# PLAN + CHECKLIST - island v2.4: drag a file OUT, and close the island when you leave it

**Status: plan only. No code has been written.** This is the document to read before v2.4
exists. Same shape as `PLAN-v2.3.md` (diagnosis - targets - design - code/tests/machine checklists).

---

## 1. What you asked for

> "when I click and hold on a file, let me drag the file across the screen, and close the island
> after I hover out of the island UI"

Two features, one version:

| | feature | today |
|---|---|---|
| **A** | **Drag-out**: press and hold a file row, carry the file anywhere on the screen, drop it (Desktop, a folder in Explorer, a chat app, an editor). | Does not exist. The island can only *receive* drops (`DragAcceptFiles` + `WM_DROPFILES`, island.c:475, island.c:403). There is no OLE drag *source*. |
| **B** | **Close on hover-out**: the whole island goes away when the pointer leaves it, and comes back when you reach for it. | Half exists. The **panel** closes when the pointer leaves (island.c:287-293, `LEAVE_GRACE` 0.35s). The **pill** never leaves: it stays on screen as a 120x36 bar forever. |

**The reading I am building on** (tell me if it is the wrong one):
- **A** = a real Windows drag-out (CF_HDROP), not a reorder inside the panel. The file leaves the
  island and the cursor carries it around the whole screen until you drop it.
- **B** = the **entire island** (pill + panel + card) closes, not just the panel - the panel
  already closes today, so that cannot be what you are asking for. A closed island comes back when
  the pointer reaches the top edge of the screen.

---

## 2. The decisions (settled - you answered, these are locked in)

| # | decision | **the answer** | what it means in the code |
|---|---|---|---|
| **D1** | What does a drag carry? | **Always just the one file under the pointer.** | the `IDataObject` hands over a single path. The row is still *selected* by the press (that stays - it is how `Ctrl+C`, `Del` and the menu work), but a drag never carries the selection with it, so a multi-selection can never be dragged away by accident. |
| **D2** | What may the drop *do*? | **Copy only.** | the island offers `DROPEFFECT_COPY` and nothing else. A drop can never move, rename or delete the file - the island's existing promise ("nothing is ever overwritten") stays true in both directions. |
| **D3** | Where is the "come back" hotspot? | **The top 12 px of the screen, in the middle 560 px.** | you reach for the top-centre, where the island already is. Touching the top-left or top-right corner does **not** pop it open. |

D2 is the promise that has to hold forever, so the copy-only rule is also written into the design
below and into the harness checks - not just into the drag code.

---

## 3. The targets (how we know it worked)

| | target | measured by |
|---|---|---|
| **P1** | Press and hold a file row, move the pointer: the file lifts and follows the cursor across the whole screen. Drop it on the Desktop or into Explorer: the file is copied there. | your machine |
| **P2** | A plain click still selects, a double-click still opens, `Ctrl`/`Shift` click still toggle/range, the wheel still pages. The drag never eats a click. | your machine + the harness |
| **P3** | The island stays **open for the whole drag**, even though the pointer leaves the island. It closes the moment the drag ends and the pointer is away. | your machine |
| **P4** | Pointer leaves the island: the whole island fades out in ~0.25s. Pointer returns to the top edge: it fades back in in ~0.2s and the panel opens when you reach the pill. | your machine |
| **P5** | A message from maddis-os still wakes a **closed** island, shows, and closes itself again after 5s. | your machine |
| **P6** | The new decisions live in **pure C** files that the Linux harness compiles for real. Build stays clean (`-Wall -Wextra -std=c17`). Footer says `v2.4`. | the sandbox, before I ship it |

---

## 4. Design

### 4.1 Feature A - the drag-out

**The gesture.** Explorer-style, no timer needed:

- Pointer down on a file row -> **selected** (that is today's behaviour, island.c:363-386 - keep it).
- Pointer moves **more than 4 px** while the button is still down -> **the drag starts**.
- Pointer up without moving -> a normal click, nothing else happens.
- So: click selects, double-click opens, press-and-move drags. All three coexist, because the
  island's panel has no drag-scroll to get in the way.

Optional polish (say if you want it): holding still for ~220 ms lifts the row a little (a
1px nudge + a brighter border) so you can see the file has "picked up" before you move.

**The plumbing** - Windows OLE drag and drop, as the **source** (Explorer is the target):

| piece | what it is | why |
|---|---|---|
| `IDataObject` | hands over the file as `CF_HDROP` (the format Explorer itself uses). Optionally `CF_DIB` too, for an image file, so it can be dropped straight into an editor. | every Windows app already understands `CF_HDROP` |
| `IDropSource` | tells OLE "keep going" / "the user pressed Esc, cancel" / which cursor to show. | the drag's own life-cycle |
| `IDragSourceHelper` + `SetBitmap` | the picture that follows the cursor: the file's own shell icon at 48 px. | without it Windows drags a grey outline of the window, which looks broken on a frameless island |
| `DoDragDrop` | runs the drag. **It blocks until the drop or a cancel.** | the standard entry point |

**The trap that decides the design: `DoDragDrop` blocks.** If it runs on the UI thread, the island
freezes mid-drag (no animation, the panel may close under the cursor). So:

- The drag runs on **its own thread**: `OleInitialize(NULL)` on it (a drag thread must be an STA
  - trap 5 in `contextforagents.md`: COM and GDI+ are per thread), build the `HDROP` there,
  `DoDragDrop`, `OleUninitialize`.
- The UI thread keeps its 60 fps loop alive, so the island can stay open, keep drawing, and show
  what is happening.
- The two threads talk through two events (start / finished). No shared pointers to the pixel
  buffer, no locks on anything but the two events and a small status word.
- The `IDataObject` lives entirely on the drag thread, so no COM marshalling of the file paths is
  needed - the paths are copied into the thread as plain text when it starts.

**In plain C, by hand.** The repo is plain C (no C++), so the two COM objects are hand-written
vtable structs: `QueryInterface/AddRef/Release` + the 9 `IDataObject` methods + the 2
`IDropSource` methods. `ole32` is already linked (Makefile:72), so no new library. The GUIDs are
local constants, like `FOLDERID_*` and `IID_IShellItemImageFactory` already are (traps 6 and 7).
No `-luuid`.

**The effect policy** - **D2, settled: `DROPEFFECT_COPY` only.** The island never offers MOVE,
so a drop can never take a file away from you. The `IDataObject` carries exactly one path (D1).

**What the island shows:**

- while dragging: the row is marked, the footer says "dragging the file", the panel stays open
  (this is the P3 rule - the drag suppresses the hover-out close).
- on a successful drop: the footer says "copied" (we cannot know *where* it went - Windows does not
  tell the source the target's name).
- on Esc / a cancelled drop: the footer says "cancelled".
- after the drag: the island closes normally as soon as the pointer is away.

**The fallbacks** (if OLE refuses to start on some machine):

1. Put the file on the clipboard as `CF_HDROP` and say "copied to the clipboard - press Ctrl+V".
2. Do nothing but say "could not start the drag".

**The one thing the drag must not break:** `actions_take_screenshot()` hides the window to take the
picture (actions.c:177) and shows it again afterwards (actions.c:208). With feature B the island can
be *closed*, so that function has to restore the state it found, not force the island open.

### 4.2 Feature B - close the island when you leave it

**The states:** `CLOSED` (hidden) -> `OPENING` (fading in) -> `OPEN` -> `CLOSING` (fading out)
-> `CLOSED`.

**The rules:**

| rule | detail |
|---|---|
| The island opens | the pointer is over the visible island (pill, panel, preview card, menu) - unchanged from today. |
| The island closes | the pointer is **not** over the visible island **and** not in the hotspot, for longer than the grace (0.35s, the same `LEAVE_GRACE` the panel uses). |
| The island comes back | the pointer is in the hotspot (see D3) while the island is closed. The island fades in and waits for the pointer to reach the pill before the panel opens. |
| The island is **never** closed while | a drag is in flight (P3), the right-click menu is open, a screenshot is being taken, or a message from maddis-os is on screen. |
| A message wakes it | a message from maddis-os forces the island open, shows the message, and closes it again by itself after 5s (P5). This is the Dynamic Island behaviour. |

**How "closed" is done.** The island fades its pixels out (the alpha in the layered window goes to
zero) and then the window is **hidden** with `SW_HIDE`. Why hide and not just fade:

- A hidden window catches **no clicks at all**. A transparent-but-visible layered window still
  catches clicks on its partially transparent edges (the rounded corners), and the window is 1080 px
  wide - I do not want a 1080 px invisible strip up there swallowing clicks.
- The timer keeps running while a window is hidden, so the island can still watch the cursor
  (`GetCursorPos` every frame, island.c:278) and open itself again.
- The wheel hook (`WH_MOUSE_LL`) stays installed, so paging works the moment the panel is open.

**The animation.** 0.25s to fade out, 0.2s to fade in, easing like the panel does today
(`panel_h += (0 - panel_h) * 0.28f`, island.c:295-300). No new animation machinery.

**One trap:** the hotspot sits at the top of the screen and the island hangs from the top
(`TOP = 6`, island.h:30). If the hotspot overlaps the pill, moving the pointer across the top
strip would close and reopen the island in a loop. The rule above avoids it: while the island is
open, "in the hotspot" keeps it open; the island only closes when the pointer is **outside both**.

### 4.3 Where the two features meet

- The pointer leaves the island to carry a file -> the island must **not** close (drag flag).
- The drag ends on the Desktop -> the pointer is far from the island -> the island closes (0.35s).
- A drag that is cancelled with Esc -> same.
- A message arrives mid-drag -> it waits until the drag is over, then wakes the island.

---

## 5. The files

| file | what changes |
|---|---|
| **NEW** `island/gesture.c` + `island/gesture.h` | **Pure C, no Windows.** The press-and-hold/move state machine (armed, moved, drag started, drag ended) **and** the island's open/closed state machine (hotspot, grace, suppressed by drag/menu/message). This is the file the Linux harness will compile for real - the same trick as `pvstate.c`, which is why v2.3's race could be caught without Windows. |
| **NEW** `island/oledrag.c` | **Windows only.** `IDataObject`, `IDropSource`, the drag helper + drag image, the drag thread, `DoDragDrop`, the status word it leaves behind for the UI. |
| `island/island.c` | the press-and-move detection in the mouse handling, the drag-active flag (which suppresses the hover-out close), the hide/show + fade for the island closing, the message-wakes-the-island rule. |
| `island/island.h` | the new constants (drag slop, hotspot size, fade times) and the new externs. |
| `island/draw.c` | the island's fade in/out, the "armed" row cue, the drag status in the footer. |
| `island/actions.c` | the screenshot restores the island's previous open/closed state instead of forcing it open (actions.c:177, 208). |
| `island/panel.c` | the hit test has to tell "the pointer is on a file row and the button is down" from "the pointer is on a file row". |
| `island/tests/extend.py` | the new checks, generated from the real sources. |
| `Makefile` | the two new files in the one-line compile (Makefile:71-72). |
| `island/island.h` (`ISLAND_VERSION`) | `L"2.4"` - the panel footer shows it. |

**Nothing else in the repo is touched.** maddis-os, the socket protocol and the launchers are out of
scope (`contextforagents.md` §2).

---

## 6. The harness checks (the Linux side, before you ever see it)

`island/tests/run.sh` compiles the **real** `panel.c`, `preview.c`, `pvstate.c`. The new
`gesture.c` joins them. New checks, all of them about decisions that can be got wrong:

1. Press, no movement, release -> **no drag**, the click still selects.
2. Press, move 3 px, release -> **no drag** (inside the slop).
3. Press, move 5 px -> **drag starts**, exactly once.
4. Press on a row -> the drag carries **that one file only**, even when other files are
   selected (D1).
5. The row is still selected by the press -> `Ctrl+C`, `Del` and the menu keep working.
6. Drag in flight -> the island **cannot close**, whatever the pointer does.
7. Drag ends -> the island may close again.
8. Pointer over the visible island -> stays open.
9. Pointer outside the island, inside the hotspot -> **stays open** (no flicker loop).
10. Pointer outside both, for longer than the grace -> closes.
11. Pointer inside the hotspot while closed -> opens.
12. Message arrives while closed -> opens (and the drag flag wins over the message, until the drag ends).
13. Menu open -> never closes.
14. The hotspot maths: the top 12 px, the middle 560 px, on any screen size.

---

## 7. The traps this could hit (and what we do about them)

| trap | what happens | what we do |
|---|---|---|
| COM is per thread | the drag thread has no apartment -> `DoDragDrop` fails and nothing drags | `OleInitialize(NULL)` on the drag thread, `OleUninitialize` at the end (trap 5) |
| `DoDragDrop` blocks | the island freezes mid-drag if it runs on the UI thread | the drag runs on its own thread |
| The drag image | Windows drags a grey outline instead of the file | `IDragSourceHelper` + `SetBitmap` with the shell icon (48 px, 32bpp ARGB). If the alpha does not survive the HBITMAP -> DIB copy, fall back to a small dark rounded tile with the file's extension - in the island's own style |
| The island closes under the cursor while you drag | the file you are carrying disappears from the screen | the drag flag suppresses every close (P3) |
| The click is eaten | the drag steals plain clicks and double-clicks | the drag only starts after 4 px of movement; a press-and-release is still a click |
| The island closes and the screenshot code reopens it | the island pops open after a screenshot it should not have opened | `actions_take_screenshot()` saves and restores the open/closed state |
| A move drop | a file disappears from the island | copy-only (D2) |
| A partially transparent edge catches a click | a 1080 px invisible strip eats clicks at the top of the screen | the island is **hidden** when closed, not just transparent |
| The hotspot and the pill overlap | the island opens and closes in a loop | "in the hotspot keeps it open" while it is open |
| `DT_NOCLIP` / the wipe margin | the old ghost-text bug comes back with new text | every new string is clipped, and the wipe keeps its 24 px margin (traps 2 and 3) |
| The build | a warning slips in | `-Wall -Wextra -std=c17`, clean, like every version |

---

## 8. What I can check here, and what only you can

**In the sandbox (before it ships):** the build is clean; the harness passes (368 checks today, more
after); the gesture and hotspot rules are checked against the real source files; the drag's
data-object plumbing is reviewed line by line.

**Only on your Windows box (there is no Windows here):** the pixels, the drag itself (does the file
follow the cursor? does Explorer accept it? does the Desktop accept it?), the drag image's alpha,
the feel of the fade, the focus, and whether a real drop in a real chat app works.

---

## 9. The machine checklist (what I will ask you to click through)

Draft, to be finished when the code exists - the same style as `CHECKLIST.md` C1-C12:

- [ ] **M1** Press and hold a file row, move: the file lifts and follows the cursor.
- [ ] **M2** Drop it on the Desktop: it is there. Drop it into a folder in Explorer: it is there.
- [ ] **M3** Drop it into a chat app / an editor: it pastes.
- [ ] **M4** A plain click still selects; a double-click still opens.
- [ ] **M5** The island stays open for the whole drag, and closes afterwards.
- [ ] **M6** Esc during a drag cancels it; the file is still in its folder.
- [ ] **M7** Nothing is ever moved or deleted by a drop (copy only, D2).
- [ ] **M8** A drag carries only the file under the pointer, even with a multi-selection (D1).
- [ ] **M9** Hover out of the island: the whole island fades away.
- [ ] **M10** Reach for the top edge: it comes back, and the panel opens when you reach the pill.
- [ ] **M11** The top strip of the screen still takes clicks when the island is closed; the
      top-left and top-right corners do **not** pop the island open (D3).
- [ ] **M12** A message from maddis-os wakes the closed island, shows, and closes itself again.
- [ ] **M13** The wheel, the arrows, the right-click menu, the screenshot button and the preview
      card all still work, open or closed.
- [ ] **M14** The footer shows `v2.4`.

---

## 10. How v2.4 ships (when it is ready)

- `island-island-v2.4-<YYYY-MM-DD>_<HHMM>.zip` - the island, the Makefile, the fonts, the tests,
  the plan and the checklist. Never `.git`, never the OS binaries.
- **ONE** copy-pasteable command in the reply: kill the old island, move the files over, build,
  run. No multi-step walkthrough.
- `taskkill.exe /F /IM island.exe` first, or the copy to `C:\maddis` fails with *Permission
  denied* and you keep the old version - and it fails silently.
- I will say plainly what I could not verify without Windows.

---

## 11. Not doing (so it is written down)

- No reordering of files inside the panel.
- No multi-file drag: a drag always carries exactly one file (D1), even when a selection exists.
- No dragging a file *onto* the island from inside the island.
- No change to the OS, the socket protocol or the launchers.
