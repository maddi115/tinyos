# island/perf - the performance work

This is where v3 lives. Everything here exists to make the island **smooth** and to
make it **cost the rest of your machine nothing**.

The plan for the whole thing is one level up: `PLAN-v3.md` (repo root, next to
PLAN-v2.4.md and PLAN-v2.5.md). This folder holds the tools and, as of Stage A,
the code.

## The rules in this folder

- **Plain C**, no C++, no frameworks.
- **No new runtime dependency** for the Windows build. `make island` stays one
  command and keeps linking only what it links today.
- **Nothing here may change how the island looks.** The look is settled; only the
  timing and the cost change.
- Every rule that v3 adds gets a **check in the harness** (`island/tests`) that
  fails the build if the rule is gone - the same way the `ShowWindow` guard
  protects the v2.5.2 bug.
- Nothing is measured on my sandbox. **The tracker runs on your machine.**

## What is in here

| file | what it is |
|---|---|
| `track.sh` | **the performance tracker.** Run it in WSL; it measures `island.exe` from the outside and prints one block you can copy back to me. |
| `bench.c` | the pixel pass from `draw.c`, on its own, so the cost of our own drawing can be measured without Windows. This is where "4.25 ms per frame with the panel open" came from. |
| `reports/` | the measurements you save (`./track.sh --save`). Every v3 change gets a "before" and an "after" report here. |

## The tracker

```bash
cd ~/tinyos/island/perf

./track.sh                     # measure right now, print the block
./track.sh --label before-A1  # a named report
./track.sh --save              # and save it into reports/
./track.sh --baseline          # with the island, then without it, then start it again:
                               #   "what does the island cost my machine?"
./track.sh --compare reports/before-A1-*.txt reports/after-A1-*.txt
./track.sh --seconds 10        # a longer sample
```

It prints a plain block like this:

```text
=== island perf report ===
label              : after-A1
when               : 2026-12-22 19:40:12
machine            : 8 vCPU, load 0.42 0.38 0.31, mem avail 9.1 GB
island.exe         : pid 8640, cpu 4.9% of one core (5 s sample)
                     rss 14.2 MB, threads 3, handles 88
system cpu         : 11.3% busy during the sample
timer jitter       : 17 ms p50 / 19 ms p95 / 41 ms max (60 samples)
frame stats        :
                 (none yet - the v3 HUD lands in Stage A)
=== end ===
```

**Copy the block between the `===` lines and paste it back.** That is the whole
hand-off: I get the numbers, you get the truth.

What each line means:

| line | what it tells us |
|---|---|
| `cpu ...% of one core` | what the island itself burns, sampled over the window |
| `rss / threads / handles` | the memory and the kernel objects it holds |
| `system cpu` | how busy the whole machine was while the island ran |
| `timer jitter` | how late a 16.7 ms sleep comes back - the judder proxy. A busy island makes this number grow. |
| `frame stats` | the island's own frame numbers, once Stage A's HUD writes them to `C:\maddis\island-perf.txt` |

## Where each v3 item will live

| v3 item | file | stage |
|---|---|---|
| the real clock (dt instead of a fake 16 ms tick) | `island/perf/clock.c` + `clock.h` | A |
| the damage tracking and the idle freeze | `island/perf/damage.c` | A |
| the dirty-rect upload and shrink-to-content | `island/perf/upload.c` (Win32 calls stay in `island/win/`) | A |
| the cached text layers | `island/perf/textcache.c` | A |
| the cheap pixels (per-row spans) | `island/perf/raster.c` (the rasterizer moves here from `draw.c`) | A |
| the cached card and menu | `island/perf/layers.c` | A |
| the debug HUD | `island/perf/hud.c` | A |
| the portable core (everything above, OS-free) | `island/core/` | B |
| the macOS shell | `island/mac/` | C |
| the Linux shell | `island/lin/` | D |

The file names above are the plan; they can change while the code is written, but
**the folder never changes meaning**: performance work in `island/perf/`, the
program itself in `island/`, the shells in `island/win|mac|lin/`.
