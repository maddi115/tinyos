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
| `track.sh` | **the performance tracker** (v1.5). Run it in WSL; it measures `island.exe` from the outside and prints one block you can copy back to me - or a **live view** that refreshes every 3 seconds and never goes quiet. |
| `bench.c` | the pixel pass from `draw.c`, on its own, so the cost of our own drawing can be measured without Windows. This is where "4.25 ms per frame with the panel open" came from. |
| `reports/` | the measurements you save (`./track.sh --save`). Every v3 change gets a "before" and an "after" report here. |

## The tracker

```bash
cd ~/tinyos/island/perf

./track.sh                     # measure right now, print the block
./track.sh --live              # LIVE: refreshes every 3 seconds, Ctrl-C to stop
./track.sh --live 1            # LIVE: refreshes every 1 second
./track.sh --label before-A1  # a named report
./track.sh --save              # and save it into reports/
./track.sh --baseline          # with the island, then without it, then start it again:
                               #   "what does the island cost my machine?"
./track.sh --compare reports/before-A1-*.txt reports/after-A1-*.txt
./track.sh --seconds 10        # a longer sample
./track.sh --selftest          # print the Windows commands it would run
./track.sh --no-powershell     # skip PowerShell entirely (if it is the thing that hangs)
./track.sh --live --ps         # the live view, and also ask PowerShell for the Windows CPU load
```

It prints a plain block like this:

```text
=== island perf report ===
label              : after-A1
when               : 2026-12-22 19:40:12
machine            : 8 vCPU (wsl), windows cores 8, load 0.42 0.38 0.31, mem avail 9.1 GB
island.exe         : pid 8640, cpu 4.9% of one core (5 s sample)
                     rss 14.2 MB, threads 3, handles 88
windows cpu load   : 11.3% (the whole Windows machine)
wsl vm cpu         : 2.1% (the Linux VM only - not your machine)
windows call time  : 130 ms p50 / 190 ms p95 / 240 ms max (8 calls)
wsl timer jitter   : 17 ms p50 / 19 ms p95 / 41 ms max (60 samples)
frame stats        :
                 (none yet - the v3 HUD lands in Stage A)
tasklist raw       : "island.exe","8640","Console","1","14,080 K","Running","maddi","0:00:12","N/A"
=== end ===
```

**Copy the block between the `===` lines and paste it back.** That is the whole
hand-off: I get the numbers, you get the truth.

What each line means:

| line | what it tells us |
|---|---|
| `cpu ...% of one core` | what the island itself burns, sampled over the window (the number that matters most) |
| `rss / threads / handles` | the memory and the kernel objects it holds |
| `windows cpu load` | **the whole Windows machine's** CPU - the "it slows down my PC" number |
| `wsl vm cpu` | the Linux virtual machine's CPU. That is *not* your machine; it is only a hint. |
| `windows call time` | how long a call into Windows takes - a Windows-side "is the machine busy" probe |
| `wsl timer jitter` | how late a 16.7 ms sleep comes back - the judder proxy |
| `frame stats` | the island's own frame numbers, once Stage A's HUD writes them to `C:\maddis\island-perf.txt` |
| `tasklist raw` | the raw Windows line the numbers came from - so a wrong number can be spotted |

`--selftest` prints the Windows commands the script runs, so they can be checked
by eye.

### the live view

\`./track.sh --live\` draws a live panel in the terminal and refreshes it every 3 seconds:

```text
=== island perf (LIVE, every 3s) ===
tick 12            2026-12-22 11:58:03   elapsed 00:36
island.exe         : pid 8640, cpu 100.0% of one core, rss 33.4 MB, threads 3, handles 88
windows cpu load   : 14.2% (the whole Windows machine, 2 s old)
windows cores      : 8
island cpu history : ▁▂▃▄▅▆▇█▇▆▅▄▃▂▁   (last ticks, 0-100% of one core)
windows call time  : 130 ms p50 / 190 ms p95 / 240 ms max
wsl timer jitter   : 17 ms p50 / 19 ms p95 / 41 ms max
frame stats        :
                 (none yet - the v3 HUD lands in Stage A)

Ctrl-C to stop. The final block is printed when you stop - copy that one.
```

The sparkline is the island's own CPU over the last ticks: it shows a flat line at
the top when the island is pegging a core, and a flat line at the bottom when v3 has
taught it to sleep. **Ctrl-C stops it and prints the copyable block**, so a live run
ends with something you can paste back.

Two honest details: the Windows CPU load needs PowerShell, and PowerShell from WSL
is slow, so it is refreshed every third tick and the age of the number is shown.
And the live view measures the island's CPU over the time since the previous tick,
so the first tick shows \`?\` (there is no previous tick to compare against).

### v1.5 - nothing touches C: before the terminal shows something

The second live run was also silent for minutes. The cause was **not** the panel
drawing any more - it was that the script's first act was to look for
`tasklist.exe` under `/mnt/c`, and **if that path stalls** (Windows asleep, the
disk in standby, a wedged interop) the script never prints a line at all. There is
no output to see and nothing to press Ctrl-C against.

So now:

- the very first line the script prints is **`island perf tracker - starting at ...`**,
  before any file is touched;
- every look at `C:` goes through `timeout -k 1 2` (a stat that hangs is killed);
- if the tools cannot be found, the tracker **says so** and keeps going - Windows
  usually wakes up;
- the live view **scrolls by default** (one block per tick, so it lands in the
  scrollback and in a paste); `--redraw` keeps the in-place version.

### v1.4 - five minutes of silence, and what caused it

The user's live run printed **nothing for over five minutes**. The cause was mine:
the live tick called into Windows **before it drew anything**, and the first thing
it called was PowerShell - whose first launch from WSL can take a very long time
(or wedge). The panel was behind that call, so the terminal looked dead, and
Ctrl-C did not even get a final block out.

The rule now: **the live view draws first and measures second.** Every call into
Windows is killed after 3 s (4 s for PowerShell), with a hard kill 2 s later.
PowerShell is **off by default** in the live view and comes back with `--ps`.
Only one tasklist call per tick (the row is parsed once instead of three times),
and if Windows does not answer, the panel says so and keeps the last numbers it
had instead of blanking.

### v1.3 - the live view must never go quiet

The first live run on the user's machine printed nothing: the tick waited for
PowerShell (whose first launch can take a while) *before* drawing the panel, so
the terminal looked frozen. Now:

- **Every call into Windows has a timeout** (8 s for PowerShell, 5 s for tasklist),
  so a stuck call cannot freeze the view.
- **The panel is drawn first**, with the cheap numbers (tasklist), and the slow
  numbers (threads/handles, the Windows CPU load) are gathered *after* the draw,
  so they show up on the next tick.
- **`--no-powershell`** skips PowerShell altogether if it is the thing that is slow.
- The live view prints "starting the live view" before the first measurement, so
  it is obvious that the tracker is alive.

### v1.1 - what changed and why

The first run on the user's machine printed `p: unbound variable` and left the
thread/handle counts empty: the PowerShell command had a `$p` in it, and bash
expanded it before PowerShell ever saw it. **The lesson:** a script that only ever
runs on my sandbox is a script that has never been run. The PowerShell commands now
live in single quotes (bash cannot touch them), `--selftest` prints them so they can
be checked by eye, and the report keeps the raw tasklist line so a wrong number can
be traced back to where it came from.

The first run also added the **Windows-side** CPU load: the old "system cpu" line
was measuring the WSL virtual machine, which is not the Windows machine the island
runs on. It now reports both, clearly labelled.

**And the first run found the reason you felt the slowdown: the island was using
100 % of one core, continuously.** A 60 fps timer that redraws and re-uploads the
whole window does exactly that. That is the number v3 has to bring down.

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
