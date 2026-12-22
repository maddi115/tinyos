# PLAN + CHECKLIST - island v2.5: what the island does when you move away

**Status: plan only. No code has been written.** v2.4.1 stays as it is until you decide.

---

## 1. What you just saw, and why it is wrong

You moved the pointer off the island and the whole thing vanished - and then it was hard to get
back. Three things are going on, and I got the first one wrong:

**1. "Close the island" - I hid the entire thing.**
When you said "close the island after I hover out the island UI", I read it as *hide everything*:
the pill, the panel, the card - and hide the window. But the part that was always useful - and
already existed in v2.3 - is **the panel closing when you move away**. That is the bit that stops
the file list covering your work. The pill going away is the bit that makes the program look dead.

**2. Once it is gone, calling it back is a precision task.**
Today the island comes back in one of two ways:
- the pointer lands on the pill's box - which is only **120 px wide**, dead centre; or
- the pointer sits in the **top 12 pixels** of the screen, across the middle 560 px.

Neither is something you do on purpose. You move the mouse to the top of the screen and hope.
That is why it felt broken.

**3. It leaves the instant you move.**
0.35 s of grace, then a 0.25 s fade, and it is gone. You get no time to notice that it was there.

**The honest summary:** v2.4.1 made the island *disappearable*, and a program that can disappear
looks like a program that crashed. The v2.3 island - always there, panel closes - never had that
problem.

---

## 2. The three decisions

Everything below follows from these. My recommendation is marked; say "as planned" and I build it.

### D1 - What is left on screen when the pointer goes away?

| | option | what it feels like | cost |
|---|---|---|---|
| **A** | **The pill stays. Only the panel closes** (the v2.3 behaviour, unchanged). | The island is always there at the top of the screen. The file list still gets out of your way. | A 120 x 36 pill is on screen all the time. That is what "close" was meant to stop. |
| **B** | **The pill stays but dims** to about 35 % when you are not using it, and lights up when you hover it. | Always there, so it is never "missing" - but quiet, so it does not nag. | One extra alpha value to draw. No new geometry. |
| **C** | **The whole island shrinks to a small tab** (about 40 x 5 px) at the top centre and stays. | Almost nothing on screen, but a handle is left, so you can see it is alive and grab it. | New drawing, new hit-testing, the most work of the four. |
| **D** | **The whole island disappears** (as it does now) - but it comes back much more easily (see D2). | Nothing on screen until you reach for it. | Still the "did it crash?" feeling. |

**My recommendation: B** - the pill never leaves, it just goes quiet. It keeps the thing you actually
asked for (the panel gets out of your way) and removes the thing that made it feel broken (the
program vanishing). If you want the absolute v2.3 behaviour, that is **A**.

### D2 - How big is the "come back" zone?

This matters whichever way D1 goes, because the island must be reachable by accident, not by
aim.

| | option | how easy |
|---|---|---|
| **A** | The **top 40 px of the screen across the middle 900 px** | You move the mouse up, anywhere near the middle of the screen, and the island is there. |
| **B** | The **whole top edge**, 12 px tall, any x | You flick to the top of the screen, anywhere. |
| **C** | The top 12 px across the middle 560 px (today) | You have to find the top edge, in the middle, within 12 px. |
| **D** | The top 100 px across the middle 900 px | Almost impossible to miss; it is a big, quiet zone at the top of the screen. |

**My recommendation: A** - the top 40 px across the middle 900 px. Generous enough that you reach
for it without thinking, small enough that it does not eat the top of your screen. B is the loosest
and also fine; D is so big that the island would keep opening while you work in a top window.

### D3 - How quickly does it go?

| | option |
|---|---|
| **A** | **It never goes** (with D1 = A or B, the pill is simply always there). |
| **B** | It fades out 0.35 s after you leave, as today. |
| **C** | It fades out only after **3 s** of the pointer being away - so a quick reach across the top does not make it flicker. |

**My recommendation: C** - with the pill dimming rather than disappearing, 3 s is long enough that
it feels calm instead of twitchy.

### The one I did not ask about (D4) - and it is the important one

**Should the island ever hide at all?** If D1 = A or B, it never hides: the pill is always on
screen. If that is what you want, D3 becomes irrelevant and the "come back" zone (D2) only matters
for the panel.

---

## 3. What does NOT change

- The **panel** still closes when you move the pointer away - that is the useful part and it is
  already there.
- The **selection** is kept when the panel closes.
- **Dragging a file out** is untouched: press a row, move, the file follows the cursor, copy only,
  one file per drag.
- The **hot zone** and the whole hidden/shown window machinery can be deleted if D1 = A/B - less
  code, fewer ways to break.

---

## 4. The checklist for your machine (for the version this produces)

- [ ] **N1** The island is on screen when the program starts, and it says hello.
- [ ] **N2** Moving the pointer off the island closes the **panel**, smoothly, and the selection stays.
- [ ] **N3** The **pill** is still there afterwards (dimmed, if D1 = B) - it never vanishes.
- [ ] **N4** Move the pointer back near the top of the screen: the island lights up and the panel
      opens when you reach the pill.
- [ ] **N5** You never have to aim for a 120 px box to get the island back.
- [ ] **N6** The preview card still appears and still disappears correctly.
- [ ] **N7** The right-click menu still opens and closes.
- [ ] **N8** The drag-out still works: press, move, drop on the Desktop, it is copied there.
- [ ] **N9** A message from maddis-os still wakes the island and shows the message.
- [ ] **N10** The camera button still takes a screenshot and the island comes back the way it was.
- [ ] **N11** The footer shows the new version.
- [ ] **N12** Nothing is ever moved or deleted by a drop.

---

## 5. What happens to the code

| decision | code |
|---|---|
| D1 = A or B | `gesture.c` loses the open/closed state machine (or keeps it only for the dimming); the window is never hidden; `gesture.c` shrinks to the drag gesture alone |
| D1 = C or D | the fade and the hide stay, plus the new tab geometry |
| D2 | one constant in `gesture.h` (`GR_HOT_H`, `GR_HOT_W`) and the matching test in `island/tests/extend.py` |
| D3 | one constant (`GR_GRACE`) and one more test |

The 425 checks stay, and the ones about the old hide/show behaviour are rewritten to match the new
rules. The drag-out is not touched by any of this.

---

## 6. One thing I want to be straight about

I shipped a behaviour you had approved on paper and then found unpleasant in the hand, and I did
not put it in front of you as "this is what it will feel like - are you sure?". The plan said the
island would hide; the checklist asked "does the island fade away?" (M9) and you ticked the plan
instead. That is on me: the polite version of this feature is the one where the **panel** closes
and the **pill** stays, and I built the dramatic one.

Tell me D1/D2/D3 (or just "as planned") and I will build it, run the harness, and ship it the same
way: one zip, one command, and a checklist you can click through.
