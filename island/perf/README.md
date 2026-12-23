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
| `track.sh` | **the performance tracker** (v1.7). Run it in WSL; it measures `island.exe` and prints one block you can copy back to me - or a **live view** that refreshes every 3 seconds and never goes quiet. A stuck Windows call can no longer silence it. |
| `collect.ps1` | **the Windows-side collector**. Runs on Windows, measures `island.exe` there, writes one line per second to `C:\maddis\island-perf.txt`. The tracker reads that file first, so the numbers do not depend on the WSL -> Windows interop. |
| `bench.c` | the pixel pass from `draw.c`, on its own, so the cost of our own drawing can be measured without Windows. This is where "4.25 ms per frame with the panel open" came from. |
| `reports/` | the measurements you save (`./track.sh --save`). Every v3 change gets a "before" and an "after" report here. |

## The tracker

```bash
cd ~/tinyos/island/perf

./track.sh                     # measure right now, print the block
./track.sh --collector         # put collect.ps1 on the Windows side and start it
./track.sh --watch             # follow the collector file (no interop - always works)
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





### v2.1 - `--live` printed NOTHING, and it was the argument parser

The v2.0 run showed the unzip and then `^C` with no output at all - not even
the start line. The cause was two lines of bash:

- \`shift 2\` with only one argument left **fails** and leaves \`$#\` unchanged,
  so the argument loop spun forever. \`--live\` with no period number hit
  exactly that.
- and the first attempt to fix it with a \`shift_n\` helper made it worse:
  \`shift\` inside a function shifts **that function's** arguments, not the
  script's, so the loop never advanced either.

The parser now checks the count before shifting and does the shifting inline.
Every combination was tested: \`--live\`, \`--live 1\`, \`--live --redraw\`,
\`--collector\`, \`--dump\`, \`--cat\`, \`--watch\`, \`--seconds 2\`,
\`--label foo\`, \`--ps\`, \`--save --label x\`.

**The lesson:** a script that only ever runs on my sandbox is a script that has
never been run. The parser was exercised here only now, and it was broken in a
way that produced *no output at all* - which is the worst kind of bug, because
it looks like the tool is doing nothing rather than being broken.

### v2.0 - the output is saved as it runs, so you can just read it

You asked for the thing that was missing: **the numbers must land on disk while
the tracker runs**, so you can kill it and still have them.

- every live tick is written to \`island/perf/reports/last.txt\`,
- the final report goes there too,
- \`./track.sh --cat\` prints that file and nothing else.

So the whole loop is now:

```bash
cd ~/tinyos/island/perf
./track.sh --live        # runs, writes last.txt every second
# ... Ctrl+C whenever you want
cat reports/last.txt     # the numbers, on disk, no re-measuring
```

### the hang that was left: win_unc ran cmd.exe at start-up

\`win_unc\` worked out the Windows path of a file on the WSL filesystem. When
\`wslpath\` was missing it fell back to **asking Windows** for the distro name -
which meant running \`cmd.exe\` at start-up, before the first measurement. That
call blocked, and that is the silence in the v1.9 run.

\`win_unc\` now uses **only** \`wslpath\` or the \`WSL_DISTRO_NAME\` environment
variable. It never executes anything. Asking Windows is only done by
\`--collector\`, where it is bounded to 5 seconds.

### v1.9 - the tracker does not go into Windows any more

Two runs on the real machine came back with the start line and then nothing.
The second one was still v1.8, and it hung in the same place: **starting the
collector**. Every operation that goes from WSL *into* Windows - copying a
file, running `cmd.exe` - can block for minutes when the Windows disk is
asleep.

So the tracker stopped going into Windows. The collector is started by **you**,
in a Windows terminal, where it is native and instant:

```bash
cd ~/tinyos/island/perf
./track.sh --collector        # prints the exact command to paste into Windows
```

It prints one line. Paste it into a Windows terminal (cmd or PowerShell), leave
the window running, and come back:

```bash
./track.sh --live             # reads the samples the collector writes
```

The collector writes **two** files:

- \`C:\maddis\island-perf.txt\` - the Windows side,
- \`~/tinyos/island/perf/island-perf.txt\` - the WSL side, reached over the
  \\wsl.localhost share. **Reading the WSL one never touches the Windows disk**,
  so the tracker works even with Windows asleep.

### --dump - everything in one command

```bash
./track.sh --dump
```

It prints the WSL-side samples, the Windows-side samples, the reports folder,
the newest live log and the raw tasklist line - and it **cannot hang**: every
read is bounded and the C: read runs in the background, so a sleeping disk
only makes that one section empty.

This is the command to paste back.

### v1.8 - the tracker was hanging on a WRITE, not on a slow read

Your run showed the start line and then nothing. The cause was mine, and it was
not the interop:

- **a READ of C: works even when Windows is asleep** (your unzip proved it -
  that is a read of \`/mnt/c/Users/adamp/Downloads\`),
- **a WRITE to C: blocks for minutes** while the disk is in standby.

The tracker copied \`collect.ps1\` onto C: with \`cp\` as its first real action.
That copy is a write, so it hung - silently, in the middle of the run, with the
panel half-drawn.

So the tracker **never writes to C: any more**. The collector is launched
straight out of the WSL filesystem over the \`\\wsl.localhost\` share:

```text
\\wsl.localhost\Ubuntu\home\maddi\tinyos\island\perf\collect.bat
```

Windows runs that .bat, which runs collect.ps1, which writes **both**:

- \`C:\maddis\island-perf.txt\` - the Windows-side copy,
- \`~/tinyos/island/perf/island-perf.txt\` - the WSL-side copy, reached over
  the 9p share. **Reading this one never touches the Windows disk at all**, so
  it works even with Windows asleep.

The tracker prefers the WSL-side copy and only falls back to the Windows one.

Even the *copy* of the collector onto C: is done by Windows itself
(\`cmd.exe /C copy\`), never by WSL - so the tracker never performs a write on
the Windows disk at all.

Two more things came out of that run:

- **every long step now prints a heartbeat** (\`... still waiting for: <cmd> (Ns
  of Ms)\`), so a slow call is visible instead of looking like a hang;
- **the tracker prints where the stats are** before it measures anything.

### where the stats live - the short answer

| where | what | how to read it |
|---|---|---|
| the terminal | the block between the \`===\` lines | just look |
| \`C:\maddis\island-perf.txt\` | the collector's raw samples, one per second | \`cat /mnt/c/maddis/island-perf.txt\` |
| \`~/tinyos/island/perf/island-perf.txt\` | the same samples, on the WSL side | \`cat ~/tinyos/island/perf/island-perf.txt\` |
| \`~/tinyos/island/perf/reports/\` | saved reports (\`--save\`) and \`live-*.log\` | \`ls -lt ~/tinyos/island/perf/reports/\` |

### v1.7 - the tracker can no longer be silenced, and the stats have a home

Two changes, both aimed at one thing: **the numbers must show up.**

**1. Every Windows call now has a deadline we own.** The old tracker used
`timeout` around the Windows binaries. `timeout` waits for the child it killed -
and if the child is stuck in the kernel (a sleeping Windows disk, a wedged
interop), `timeout` waits too, forever. That is the actual cause of the
silence: not a slow call, but a call that never returns and never dies.

So `win_run()` replaces `timeout`: the Windows command runs as a background job
that writes a done-marker when it finishes, and **we poll for the marker
ourselves**. When the deadline passes we walk away and leave the stuck job
behind. The tracker never waits for a job it cannot kill.

`--selftest` proves it on demand:

```text
deadline self-test (a job that never finishes must be abandoned):
  win_run 2 sleep 60 -> took 2018 ms, timed_out=1 (expected ~2000 ms / 1)
```

**2. The Windows tools are probed lazily.** Probing them at startup cost up to
14 seconds when Windows was asleep - that is most of the silence. Now nothing is
probed until a number actually needs it, so the tracker starts instantly.

**3. A second, independent way to get the numbers: the collector.**
`collect.ps1` runs **on Windows**, measures `island.exe` there, and appends one
line per sample to `C:\maddis\island-perf.txt`:

```text
2026-12-22T20:31:02 pid=8640 cpu=12.0 cpu1=100.0 rss=33.6MB thr=3 hnd=88 mach=12.1%
```

The WSL tracker reads that file first, because reading a file does not cross the
WSL -> Windows boundary at all. `cpu1` is the island's own CPU as a percent of
one core, `mach` is the whole Windows machine's load. The tracker falls back to
`tasklist.exe` when the file is not there.

## Where the stats live

| where | what | how to read it |
|---|---|---|
| the terminal | the block between the `===` lines, and one panel per live tick | just look |
| `C:\maddis\island-perf.txt` | the collector's raw samples, one per second | `cat /mnt/c/maddis/island-perf.txt` |
| `~/tinyos/island/perf/reports/` | saved reports (`--save`) and the live log | `ls -lt ~/tinyos/island/perf/reports/` |

The live run writes `live-<stamp>.log` (every tick) and `live-<stamp>.txt`
(the final block) into `reports/`, and prints both paths when it stops.

## The collector

Run it on Windows - no WSL involved:

```bat
C:\maddis\collect.bat
```

or by hand:

```bat
powershell -NoProfile -ExecutionPolicy Bypass -File C:\maddis\collect.ps1
```

The tracker can put it in place and start it for you:

```bash
./track.sh --collector        # copies collect.ps1 to C:\maddis and starts it
./track.sh --watch            # follow the collector file - no interop, always works
```

`--watch` is the mode that cannot fail: it only reads a text file, so it works
even when Windows is asleep and the WSL interop is wedged.

### v1.6 - the tools are PROBED, not stat-ed

The last silence had one more layer: finding `tasklist.exe` meant a **stat** on
`/mnt/c`, and a stat against a sleeping Windows disk can block for a very long
time. So the tools are now found by **running** them (inside a timeout) instead of
looking at them - one touch of `C:` per tool, always bounded.

And the live view **heals**: if tasklist was not answering when the tracker
started, it is re-probed every third tick, so the island numbers appear by
themselves the moment Windows wakes up - no restart needed.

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
