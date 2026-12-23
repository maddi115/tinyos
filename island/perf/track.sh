#!/usr/bin/env bash
# island/perf/track.sh - the island's performance tracker (v1.7).
#
# Run it in WSL (Ubuntu). It measures island.exe running on Windows from the
# outside and prints one plain block you can copy straight back.
#
#   ./track.sh                    measure now
#   ./track.sh --collector         copy collect.ps1 to C:\maddis and start it there
#   ./track.sh --watch             follow the collector file (no interop, always works)
#   ./track.sh --live             LIVE view, one block every 3 seconds (Ctrl-C to stop)
#   ./track.sh --live 1           LIVE view, every 1 second
#   ./track.sh --live --redraw    LIVE view, redrawn in place instead of scrolling
#   ./track.sh --live --ps        LIVE view, and also ask PowerShell for the
#                                 Windows machine's CPU load (slow from WSL)
#   ./track.sh --label before     label the report
#   ./track.sh --save             also write it to island/perf/reports/
#   ./track.sh --baseline         measure with the island, then without it,
#                                 then start it again: "what does it cost my machine?"
#   ./track.sh --seconds 10       longer sample (default 5)
#   ./track.sh --compare a.txt b.txt   compare two saved reports
#   ./track.sh --selftest         print the Windows commands it would run
#
# WHERE THE STATS LIVE
#   terminal : the block between the === lines, and one panel per live tick
#   files    : island/perf/reports/   --save snapshots + live-*.log of every tick
#   windows  : C:\maddis\island-perf.txt  (written by the island's own HUD,
#              that arrives with v3 stage A - not yet)
#
# v1.7 rule: a wedged or asleep Windows drive can NEVER block this script.
# Every call into Windows runs as a background job with a deadline we own.
# We never "wait" for it. 'timeout' waits for a child it cannot kill, which
# is exactly why an asleep C: used to silence this tracker completely.

set -u

# 1) the very first thing: a line on the screen, before any file is touched
# A WRITE to a sleeping Windows disk blocks for minutes. A READ of the same
# drive is fine. That asymmetry caused every silence: the tracker used to
# copy a file onto C: before it printed anything. So: this script only
# READS /mnt/c. It writes nothing there, ever.
WROTE_TO_MNT_C=0

# the banner is printed AFTER --cat is handled, so --cat prints only the file

# if this script is killed, do not leave the stuck Windows jobs behind
WD_STUCK_PIDS=""
cleanup_jobs() {
  local p
  for p in $WD_STUCK_PIDS; do
    pkill -9 -P "$p" 2>/dev/null || true
    kill -9 "$p" 2>/dev/null || true
  done
}
trap cleanup_jobs EXIT

SELF_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPORT_DIR="$SELF_DIR/reports"
# The newest output is ALWAYS written here, tick by tick, while the tracker
# runs. So even if you Ctrl+C (or kill it), the last thing it saw is on
# disk:  cat ~/tinyos/island/perf/reports/last.txt
LAST_FILE="$REPORT_DIR/last.txt"

LABEL=""
SAMPLE=5
SAVE=0
BASELINE=0
LIVE=0
PERIOD=3
USE_PS=0
REDRAW=0
COMPARE_A=""
COMPARE_B=""
SELFTEST=0
NOPOWERSHELL=0
COLLECTOR=0
WATCH=0
DUMP=0
CAT=0

# Two rules for this parser:
#   1. "shift 2" with one argument left FAILS and leaves $# unchanged, so
#      the loop would spin forever. The count is checked before shifting.
#   2. "shift" inside a function shifts THAT function's arguments, not the
#      script's - so the shifting is done inline here, never in a helper.
while [ $# -gt 0 ]; do
  case "$1" in
    --collector) COLLECTOR=1; shift ;;
    --dump) DUMP=1; shift ;;
    --cat) CAT=1; shift ;;
    --watch) WATCH=1; shift ;;
    --label) LABEL="${2:-}"; if [ $# -ge 2 ]; then shift 2; else shift; fi ;;
    --seconds) SAMPLE="${2:-5}"; if [ $# -ge 2 ]; then shift 2; else shift; fi ;;
    --save) SAVE=1; shift ;;
    --baseline) BASELINE=1; shift ;;
    --live) LIVE=1
            PERIOD=3
            case "${2:-}" in ''|*[!0-9]*) ;; *) PERIOD="$2" ;; esac
            if [ $# -ge 2 ]; then shift 2; else shift; fi ;;
    --ps) USE_PS=1; shift ;;
    --redraw) REDRAW=1; shift ;;
    --compare) COMPARE_A="${2:-}"; COMPARE_B="${3:-}"
               if [ $# -ge 3 ]; then shift 3; else shift; fi ;;
    --selftest) SELFTEST=1; shift ;;
    --no-powershell) NOPOWERSHELL=1; shift ;;
    --help|-h) sed -n '2,32p' "$0" | sed 's/^# //'; exit 0 ;;
    *) echo "unknown option: $1 (try --help)"; exit 2 ;;
  esac
done

# --cat prints the last output the tracker saved and nothing else.
# It is handled here, before any measurement, so it is instant.
if [ "$CAT" -eq 1 ]; then
  if [ -s "$LAST_FILE" ]; then
    cat "$LAST_FILE"
  else
    echo "(no output saved yet - run ./track.sh --live or ./track.sh first)"
  fi
  exit 0
fi

echo "island perf tracker v1.7 - starting at $(date '+%Y-%m-%d %H:%M:%S')"
echo ""
echo "WHERE THE STATS ARE"
echo "  terminal     : this panel - the block between the === lines"
echo "  windows file : C:\\maddis\\island-perf.txt   (the collector, one line per second)"
echo "  wsl reports  : ~/tinyos/island/perf/reports/   (saved reports + live logs)"
echo ""
echo "Reading the collector file first (no interop needed)..."

ESC="$(printf '\033')"
SPARK=(▁ ▂ ▃ ▄ ▅ ▆ ▇ █)

# ---------------------------------------------------------------------------
# the one thing that matters: a Windows call that never finishes must not
# freeze the tracker. We run it in the background and poll for a done-marker
# ourselves. After the deadline we walk away and leave the stuck job behind.
# ---------------------------------------------------------------------------
WD_OUT=""
WD_RC=""
WD_TIMED_OUT=0

win_run() {
  # win_run <seconds> <command...>
  # Runs the command with a deadline WE own. The command runs as a background
  # job that drops a done-marker; we poll for the marker ourselves. When the
  # deadline passes we walk away and leave the job behind. We never wait for a
  # job we cannot kill - that is what "timeout" used to do, and it is why a
  # sleeping Windows drive could silence this tracker completely.
  WD_OUT=""; WD_RC=""; WD_TIMED_OUT=0
  local secs="$1"; shift
  local out rc_file pid waited label
  out="$(mktemp "${TMPDIR:-/tmp}/islandwin.XXXXXX")" || return 1
  rc_file="$out.rc"
  label="$*"
  ( "$@" >"$out" 2>&1; printf '%s' "$?" >"$rc_file" ) &
  pid=$!
  WD_STUCK_PIDS="$WD_STUCK_PIDS $pid"
  waited=0
  while [ ! -f "$rc_file" ]; do
    sleep 0.2
    waited=$((waited+1))
    # a heartbeat: the tracker must NEVER sit silent
    if [ $((waited % 10)) -eq 0 ] && [ "$secs" -ge 3 ]; then
      local short="${label:0:60}"
      echo "   ... still waiting for: $short  ($((waited/5))s of ${secs}s)" >&2
    fi
    if [ "$waited" -ge $((secs*5)) ]; then
      WD_TIMED_OUT=1
      break
    fi
  done
  if [ "$WD_TIMED_OUT" = "0" ]; then
    WD_RC="$(cat "$rc_file" 2>/dev/null)"
    WD_OUT="$(cat "$out" 2>/dev/null)"
  fi
  rm -f "$rc_file" "$out" 2>/dev/null
  if [ "$WD_TIMED_OUT" = "1" ]; then
    # the job is stuck (Windows asleep / interop wedged). We do NOT wait for it.
    # kill what we can, then walk away - that is the whole point of this script.
    pkill -9 -P "$pid" 2>/dev/null || true
    kill -9 "$pid" 2>/dev/null || true
  fi
  return 0
}

# the Windows tools: probed by RUNNING them, never by stat-ing them
probe() {
  # probe <seconds> <exe> <args...>   -> 0 if it really answered, 1 if not
  win_run "$@"
  [ "$WD_TIMED_OUT" = "0" ] || return 1
  [ "$WD_RC" = "127" ] && return 1            # command not found
  case "$WD_OUT" in
    *"No such file"*|*"not recognized"*|*"cannot find"*) return 1 ;;
  esac
  return 0
}

# is this path on C: there?  (bounded, and it never blocks)
win_exists() {
  win_run 2 bash -c '[ -e "$1" ]' _ "$1"
  [ "$WD_TIMED_OUT" = "0" ] && [ "$WD_RC" = "0" ]
}

# The Windows tools are probed LAZILY. Probing them at startup cost up to
# 14 seconds when Windows was asleep, which is most of the "the tracker shows
# nothing" silence. Now nothing is probed until a number actually needs it.
TASKLIST=""
TASKKILL=""
POWERSHELL=""

# Every call into Windows has a deadline.
TO_TIMEOUT=3
PS_TIMEOUT=8

ensure_tasklist() {
  [ -n "$TASKLIST" ] && return 0
  local c
  for c in /mnt/c/Windows/System32/tasklist.exe /mnt/c/Windows/SysWOW64/tasklist.exe; do
    if probe 4 "$c" '/FI' 'IMAGENAME eq __probe__' '/FO' 'CSV' '/NH'; then
      TASKLIST="$c"
      echo "tasklist.exe is back: $TASKLIST"
      return 0
    fi
  done
  return 1
}

ensure_taskkill() {
  [ -n "$TASKKILL" ] && return 0
  local c
  for c in /mnt/c/Windows/System32/taskkill.exe /mnt/c/Windows/SysWOW64/taskkill.exe; do
    if probe 4 "$c" '/?'; then TASKKILL="$c"; return 0; fi
  done
  return 1
}

ensure_powershell() {
  [ "$NOPOWERSHELL" = "1" ] && return 1
  [ -n "$POWERSHELL" ] && return 0
  local c
  for c in /mnt/c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe /mnt/c/Windows/System32/powershell.exe; do
    if probe 6 "$c" -NoProfile -Command "exit 0"; then POWERSHELL="$c"; return 0; fi
  done
  return 1
}

PS_ISLAND='$p=Get-Process -Name island -ErrorAction SilentlyContinue|Select-Object -First 1; if($p){Write-Output ($p.Threads.Count.ToString()+"|"+$p.Handles.ToString()+"|"+[int]($p.WorkingSet64/1024)+"|"+$env:NUMBER_OF_PROCESSORS)}'
PS_LOAD='$c=Get-CimInstance Win32_Processor|Measure-Object -Property LoadPercentage -Average; Write-Output ([math]::Round($c.Average,1))'

# ---------- the Windows-side collector file ----------
# collect.ps1 runs ON Windows and writes one line per sample here:
#   2026-12-22T20:31:02 pid=8640 cpu=11.3 cpu1=100.0 rss=33.4MB thr=3 hnd=88 mach=11.3%
# Reading a file is far kinder to a sleeping C: than running tasklist.exe.
PERF_FILE="/mnt/c/maddis/island-perf.txt"
PERF_WIN="C:\\maddis\\island-perf.txt"
PERF_WIN_DIR="C:\\maddis"
PF_PID=""; PF_CPU=""; PF_RSS=""; PF_THR=""; PF_HND=""; PF_MACH=""; PF_STAMP=""; PF_AGE=""

# Two possible homes for the collector's output:
#   $PERF_FILE  - C:\maddis\island-perf.txt, seen from WSL as /mnt/c/...
#   $PERF_LOCAL - the same file inside the WSL filesystem, reached from
#                 Windows over the \\wsl.localhost share.
# The WSL one is preferred: reading it never touches the Windows disk at all.
PERF_LOCAL="$SELF_DIR/island-perf.txt"
PERF_LOCAL_WIN=""   # filled in after win_unc is defined

perf_read_file() {
  # perf_read_file <path> - last sample line, bounded
  win_run 3 tail -1 "$1"
  [ "$WD_TIMED_OUT" = "0" ] || return 1
  printf '%s' "$WD_OUT" | tr -d '\r' | grep -E 'pid=[0-9]+' | tail -1
}

perf_file_line() {
  local line
  line="$(perf_read_file "$PERF_LOCAL")"
  if [ -z "$line" ]; then
    line="$(perf_read_file "$PERF_FILE")"
  fi
  printf '%s' "$line"
}

# Does the collector's output folder exist on the Windows side?
# A read, not a write - reads of C: are safe even when the disk is asleep.
perf_dir_ready() {
  win_run 2 bash -c '[ -d "$1" ]' _ "$PERF_WIN_DIR"
  [ "$WD_TIMED_OUT" = "0" ] && [ "$WD_RC" = "0" ]
}

perf_file_parse() {
  local line="$1" v
  PF_STAMP="$(printf '%s' "$line" | awk '{print $1}')"
  PF_PID="$(printf '%s' "$line" | grep -o 'pid=[0-9]*' | head -1 | cut -d= -f2)"
  PF_CPU="$(printf '%s' "$line" | grep -o 'cpu1=[0-9.]*' | head -1 | cut -d= -f2)"
  PF_RSS="$(printf '%s' "$line" | grep -o 'rss=[0-9.]*' | head -1 | cut -d= -f2)"
  PF_THR="$(printf '%s' "$line" | grep -o 'thr=[0-9]*' | head -1 | cut -d= -f2)"
  PF_HND="$(printf '%s' "$line" | grep -o 'hnd=[0-9]*' | head -1 | cut -d= -f2)"
  PF_MACH="$(printf '%s' "$line" | grep -o 'mach=[0-9.]*' | head -1 | cut -d= -f2)"
  [ -n "$PF_PID" ] || return 1
  return 0
}

# how old is the last sample, in seconds? (bounded stat, never blocks)
perf_file_age() {
  local m now f
  for f in "$PERF_LOCAL" "$PERF_FILE"; do
    win_run 3 stat -c %Y "$f"
    [ "$WD_TIMED_OUT" = "0" ] || continue
    m="$(printf '%s' "$WD_OUT" | tr -d '\r' | head -1 | tr -cd '0-9')"
    [ -n "$m" ] || continue
    now="$(date +%s)"
    echo $(( now - m ))
    return
  done
  echo 9999
}

# put collect.ps1 on the Windows side and start it there.
# Every step is bounded - if C: is asleep we simply say so and carry on.
# The Windows path for a file on the WSL filesystem.
# Windows can reach it over \\wsl.localhost, so we can run the collector
# from the repo itself - no copy onto C: needed.
win_unc() {
  # win_unc <linux path> -> the Windows path of a file on the WSL filesystem.
  # This NEVER executes anything. It only reads wslpath (a local program) or
  # the WSL_DISTRO_NAME environment variable. Asking Windows for the distro
  # name would mean running cmd.exe at start-up, and that call is exactly
  # what used to hang this script before it printed a single line.
  local p="$1" out=""
  if command -v wslpath >/dev/null 2>&1; then
    out="$(wslpath -w "$p" 2>/dev/null)"
  fi
  if [ -z "$out" ] && [ -n "${WSL_DISTRO_NAME:-}" ]; then
    local BS distro rel
    BS="$(printf '\134')"
    distro="$WSL_DISTRO_NAME"
    rel="$(printf '%s' "${p#/}" | tr '/' '\134')"
    out="${BS}${BS}wsl.localhost${BS}${distro}${BS}${rel}"
  fi
  printf '%s' "$out"
}

# The name of this distro, as Windows sees it. WSL_DISTRO_NAME is normally
# set; if it is not, ask Windows what distros it can see over the
# \\wsl.localhost share. That call is bounded like every other one.
# Only used by --collector, and only when the env var is missing.
# It is a bounded call, so it can hang for at most 5 seconds - never forever.
wsl_distro_name() {
  local d="${WSL_DISTRO_NAME:-}"
  [ -n "$d" ] && { printf '%s' "$d"; return; }
  win_run 5 /mnt/c/Windows/System32/cmd.exe /C dir /b "$WSL_SHARE"
  if [ "$WD_TIMED_OUT" = "0" ] && [ -n "$WD_OUT" ]; then
    d="$(printf '%s' "$WD_OUT" | tr -d '\r' | grep -E '^[A-Za-z0-9._-]+$' | head -1)"
  fi
  printf '%s' "$d"
}

# win_unc is defined now, so the Windows path of the local sample file is
BS="$(printf '\134')"
WSL_SHARE="${BS}${BS}wsl.localhost${BS}"
PERF_LOCAL_WIN="$(win_unc "$PERF_LOCAL")"
# the file arguments of the collector command, for the hint in the report.
# If the UNC path cannot be worked out, fall back to the Windows copy.
COLLECTOR_CMD="-File \"$(win_unc "$SELF_DIR/collect.ps1")\" -OutFile \"$PERF_WIN\" -OutFile2 \"$PERF_LOCAL_WIN\""
[ -n "$PERF_LOCAL_WIN" ] || COLLECTOR_CMD="-File C:\\maddis\\collect.ps1"

# dump everything the tracker knows, without ever blocking.
# Every read is bounded; the C: read runs in the background so a sleeping
# disk can only make that ONE section empty, never hang the whole command.
dump_mode() {
  echo ""
  echo "=== 1. WSL-side samples ($PERF_LOCAL) ==="
  if [ -s "$PERF_LOCAL" ]; then
    tail -20 "$PERF_LOCAL"
  else
    echo "(empty - the collector has not written here yet)"
  fi
  echo ""
  echo "=== 2. Windows-side samples (C:\\maddis\\island-perf.txt) ==="
  ( win_run 6 cat "$PERF_FILE" > "$REPORT_DIR/.dump_win.txt" 2>&1 ) &
  local dp=$!
  local i=0
  while kill -0 "$dp" 2>/dev/null && [ "$i" -lt 70 ]; do sleep 0.1; i=$((i+1)); done
  if [ -s "$REPORT_DIR/.dump_win.txt" ]; then
    tail -20 "$REPORT_DIR/.dump_win.txt" | grep -E 'pid=[0-9]+|No such|cannot|error' || tail -3 "$REPORT_DIR/.dump_win.txt"
  else
    echo "(empty, or C: did not answer in time - that is fine, section 1 has the numbers)"
  fi
  rm -f "$REPORT_DIR/.dump_win.txt"
  echo ""
  echo "=== 3. reports folder ==="
  ls -lt "$REPORT_DIR" 2>&1 | head -15
  echo ""
  echo "=== 4. newest live log ==="
  local f
  f="$(ls -t "$REPORT_DIR"/live-*.log 2>/dev/null | head -1)"
  if [ -n "$f" ]; then
    echo "$f"
    tail -30 "$f"
  else
    echo "(no live log yet)"
  fi
  echo ""
  echo "=== 5. the island, seen from Windows right now ==="
  if [ -n "$TASKLIST" ] || ensure_tasklist; then
    local row
    row="$(island_row)"
    if [ -n "$row" ]; then
      echo "$row"
    else
      echo "(tasklist.exe did not answer - Windows is asleep)"
    fi
  else
    echo "(tasklist.exe did not answer - Windows is asleep)"
  fi
  echo ""
  echo "COPY everything above and paste it back."
  echo ""
}

# The collector runs ON Windows and writes C:\\maddis\\island-perf.txt.
# We never write to C: from here. A WRITE to a sleeping Windows disk blocks
# for minutes; a READ of the same drive is fine. That asymmetry is why the
# tracker used to go silent: it copied a file onto C: before printing
# anything. So now the .bat wrapper is written on the WSL side (a normal
# Linux file) and Windows runs it straight out of the WSL filesystem.
start_collector() {
  local src="$SELF_DIR/collect.ps1"
  local bat="$SELF_DIR/collect.bat"
  if [ ! -f "$src" ]; then
    echo "collect.ps1 is missing next to this script."
    echo "it should sit next to track.sh in island/perf/"
    return 1
  fi

  # The .bat is written on the WSL side (a normal Linux file - fast and
  # safe). Every path in it is baked in, so it works from anywhere.
  # It writes BOTH: the Windows file and a copy inside the WSL filesystem.
  # Reading the WSL copy never touches the Windows disk at all.
  local psunc batunc
  psunc="$(win_unc "$src")"
  batunc="$(win_unc "$bat")"
  if [ -z "$psunc" ] || [ -z "$batunc" ]; then
    echo "cannot work out the Windows path of the collector."
    echo "start it by hand in a WINDOWS terminal (cmd or PowerShell):"
    echo "  powershell -NoProfile -ExecutionPolicy Bypass -File C:\\maddis\\collect.ps1"
    return 1
  fi
  COLLECTOR_CMD="-File \"$psunc\" -OutFile \"$PERF_WIN\" -OutFile2 \"$PERF_LOCAL_WIN\""

  printf '%s\n' \
    '@echo off' \
    "powershell -NoProfile -ExecutionPolicy Bypass -File \"$psunc\" -OutFile \"$PERF_WIN\" -OutFile2 \"$PERF_LOCAL_WIN\"" \
    > "$bat" 2>/dev/null || { echo "could not write $bat"; return 1; }

  # We do NOT launch the collector from here. Every call that goes from
  # WSL into Windows - copying a file, running cmd.exe - can block for
  # minutes when the Windows disk is asleep, and that is what silenced this
  # tracker twice. So we print the command and let YOU run it in a Windows
  # terminal, where it is native and instant.
  echo ""
  echo "=========================================================="
  echo " PASTE THIS INTO A WINDOWS TERMINAL (cmd or PowerShell)"
  echo "=========================================================="
  echo ""
  echo "powershell -NoProfile -ExecutionPolicy Bypass $COLLECTOR_CMD"
  echo ""
  echo "It opens a PowerShell window that prints one line per second."
  echo "Leave it running. Ctrl+C in THAT window stops it."
  echo ""
  echo "Then come back here and run:  ./track.sh --live"
  echo ""
  return 1
}

# The collector has to be RUNNING on Windows for the numbers to be fresh.
# If it is not (no file, or the file is old), we put it in place and start it.
COLLECTOR_LAST_TRY=0
collector_fresh() {
  local age
  age="$(perf_file_age)"
  [ "$age" -lt 12 ] 2>/dev/null
}

ensure_collector() {
  collector_fresh && return 0
  local now
  now="$(ms_now)"
  # do not retry on every tick - once every 20 s is plenty
  if [ $(( now - COLLECTOR_LAST_TRY )) -lt 20000 ]; then return 1; fi
  COLLECTOR_LAST_TRY="$now"
  start_collector >/dev/null 2>&1
}

# --watch: follow the collector file and nothing else.
# No tasklist.exe, no PowerShell, no interop - just a file read. This is the
# mode that cannot be silenced by a sleeping Windows drive.
watch_mode() {
  local last="" line age
  trap live_finish INT TERM
  echo "watching $PERF_WIN   (Ctrl-C to stop)"
  echo "the collector must be running on Windows - start it with --collector"
  echo ""
  while [ "$LIVE_STOP" -eq 0 ]; do
    line="$(perf_file_line)"
    if [ -n "$line" ] && [ "$line" != "$last" ]; then
      last="$line"
      age="$(perf_file_age)"
      printf '%s   (%s s old)\n' "$line" "$age"
    else
      ensure_collector
    fi
    sleep 1
  done
  trap - INT TERM
  echo ""
  echo "the whole run is in the file on the Windows side: $PERF_WIN"
}

# ---------- small helpers ----------
now_stamp() { date +%Y-%m-%d_%H%M; }
now_readable() { date '+%Y-%m-%d %H:%M:%S'; }
ms_now() { date +%s%3N 2>/dev/null || echo 0; }
elapsed_str() {
  local s="$1" h m
  h=$((s/3600)); m=$((s%3600/60)); s=$((s%60))
  printf "%02d:%02d:%02d" "$h" "$m" "$s"
}

system_cpu_snapshot() {
  awk '/^cpu /{t=0;i=0; for(n=2;n<=NF;n++){t+=$n; if(n==4||n==5) i+=$n} print t, i}' /proc/stat
}

wsl_cpu_between() {
  local a="$1" b t1 i1 t2 i2 dt di
  b="$(system_cpu_snapshot)"
  t1="${a%% *}"; i1="${a##* }"; t2="${b%% *}"; i2="${b##* }"
  dt=$((t2-t1)); di=$((i2-i1))
  [ "$dt" -le 0 ] && { echo 0; return; }
  awk -v dt="$dt" -v di="$di" 'BEGIN{p=(dt-di)*100.0/dt; printf "%.1f", p}'
}

wsl_cpu_pct() {
  local a b
  a="$(system_cpu_snapshot)"; sleep "$1"; b="$(system_cpu_snapshot)"
  wsl_cpu_between "$a"
}

win_cpu_pct() {
  ensure_powershell || return 1
  [ -n "$POWERSHELL" ] || return 1
  local n=3 s=0 v i
  for i in $(seq 1 "$n"); do
    win_run "$PS_TIMEOUT" "$POWERSHELL" -NoProfile -Command "$PS_LOAD"
    v="$(printf '%s' "$WD_OUT" | tr -d '\r' | grep -E '^[0-9]+(\.[0-9]+)?$' | head -1)"
    [ -n "$v" ] && s="$(awk -v a="$s" -v b="$v" 'BEGIN{print a+b}')"
    [ "$i" -lt "$n" ] && sleep 1
  done
  awk -v s="$s" -v n="$n" 'BEGIN{if(n>0) printf "%.1f", s/n; else print ""}'
}

island_row() {
  ensure_tasklist || return 1
  [ -n "$TASKLIST" ] || return 1
  win_run "$TO_TIMEOUT" "$TASKLIST" '/FI' 'IMAGENAME eq island.exe' '/FO' 'CSV' '/NH' '/V'
  [ "$WD_TIMED_OUT" = "0" ] || return 1
  printf '%s' "$WD_OUT" | tr -d '\r' | awk -F'","' 'tolower($1) ~ /island.exe/ {print; exit}'
}

island_pid()   { island_row | awk -F'","' '{gsub(/"/,"",$2); print $2}'; }
island_rss_kb(){ island_row | awk -F'","' '{gsub(/"/,"",$5); gsub(/[^0-9]/,"",$5); print $5}'; }
island_cpu_s() {
  island_row | awk -F'","' '{gsub(/"/,"",$8); split($8,a,":"); print a[1]*3600+a[2]*60+a[3]}'
}
island_raw()   { island_row; }

island_ps() {
  ensure_powershell || return 1
  [ -n "$POWERSHELL" ] || return 1
  win_run "$PS_TIMEOUT" "$POWERSHELL" -NoProfile -Command "$PS_ISLAND"
  [ "$WD_TIMED_OUT" = "0" ] || return 1
  printf '%s' "$WD_OUT" | tr -d '\r' | grep -E '^[0-9]+\|[0-9]+\|[0-9]+\|[0-9]+$' | head -1
}

win_latency() {
  [ -n "$TASKLIST" ] || { echo "0 0 0 0"; return; }
  local n="${1:-8}" i t0 t1 out=""
  for i in $(seq 1 "$n"); do
    t0="$(ms_now)"
    win_run "$TO_TIMEOUT" "$TASKLIST" '/FI' 'IMAGENAME eq island.exe' '/FO' 'CSV' '/NH'
    t1="$(ms_now)"
    out="$out $((t1-t0))"
  done
  echo "$out" | tr ' ' '\n' | grep -E '^[0-9]+$' | sort -n | awk '
    {a[NR]=$1}
    END{if(NR==0){print "0 0 0 0"; exit}
         printf "%d %d %d %d", a[int((NR-1)*0.5)+1], a[int((NR-1)*0.95)+1], a[NR], NR}'
}

jitter() {
  local n="${1:-60}" i t0 t1 out=""
  for i in $(seq 1 "$n"); do
    t0="$(ms_now)"; sleep 0.016; t1="$(ms_now)"
    out="$out $((t1-t0))"
  done
  echo "$out" | tr ' ' '\n' | grep -E '^[0-9]+$' | sort -n | awk '
    {a[NR]=$1}
    END{if(NR==0){print "0 0 0 0"; exit}
         printf "%d %d %d %d", a[int((NR-1)*0.5)+1], a[int((NR-1)*0.95)+1], a[NR], NR}'
}

machine_line() {
  local ncpu mem wincpu
  ncpu="$(nproc 2>/dev/null || echo '?')"
  mem="$(awk '/MemAvailable/{printf "%.1f GB", $2/1048576}' /proc/meminfo 2>/dev/null)"
  wincpu="${WIN_CORES:-?}"
  echo "$ncpu vCPU (wsl), win cores $wincpu, load $(cut -d' ' -f1 /proc/loadavg 2>/dev/null), mem $mem"
}

row_field_pid()  { printf '%s' "$1" | awk -F'","' '{gsub(/"/,"",$2); print $2}'; }
row_field_rss()  { printf '%s' "$1" | awk -F'","' '{gsub(/"/,"",$5); gsub(/[^0-9]/,"",$5); print $5}'; }
row_field_cpu()  { printf '%s' "$1" | awk -F'","' '{gsub(/"/,"",$8); split($8,a,":"); print a[1]*3600+a[2]*60+a[3]}'; }

measure() {
  WSL_CPU="$(wsl_cpu_pct "$SAMPLE")"
  WIN_CPU=""
  ISL_TH=""; ISL_HS=""; WIN_CORES=""

  # FIRST: the collector file (written by a script running ON Windows).
  # It carries everything: pid, cpu, rss, threads, handles and the machine load.
  # SECOND: tasklist.exe across the WSL -> Windows boundary.
  ISL_SRC="none"
  if perf_file_parse "$(perf_file_line)"; then
    ISL_PID="$PF_PID"
    ISL_RSS=""
    ISL_RAW="$PF_STAMP (from the collector file $PERF_WIN)"
    ISL_SRC="collector file"
    ISL_CPU="$PF_CPU"
    ISL_TH="$PF_THR"
    ISL_HS="$PF_HND"
    [ -n "$PF_MACH" ] && WIN_CPU="$PF_MACH"
  else
    ensure_collector
    ROW="$(island_row)"
    ISL_PID="$(row_field_pid "$ROW")"
    ISL_RSS="$(row_field_rss "$ROW")"
    ISL_RAW="$ROW"
    ISL_SRC="tasklist.exe"
    if [ "$USE_PS" = "1" ]; then
      PS_LINE="$(island_ps || true)"
      ISL_TH="${PS_LINE%%|*}"
      ISL_HS="$(printf '%s' "$PS_LINE" | cut -d'|' -f2)"
      WIN_CORES="$(printf '%s' "$PS_LINE" | cut -d'|' -f4)"
      [ -n "$PS_LINE" ] && [ -z "$ISL_RSS" ] && ISL_RSS="$(printf '%s' "$PS_LINE" | cut -d'|' -f3)"
    fi
    local c0 c1
    c0="$(row_field_cpu "$ROW")"
    if [ -n "$c0" ]; then
      sleep "$SAMPLE"
      c1="$(row_field_cpu "$(island_row)")"
      ISL_CPU="$(awk -v a="$c0" -v b="$c1" -v t="$SAMPLE" 'BEGIN{d=b-a; if(d<0)d=0; printf "%.1f", d*100.0/t}')"
    else
      ISL_CPU="0.0"
    fi
  fi

  # the machine load: the collector already gave it to us, otherwise ask
  # PowerShell (slow from WSL, so only when it is actually asked for)
  if [ -z "$WIN_CPU" ] && [ "$USE_PS" = "1" ]; then
    WIN_CPU="$(win_cpu_pct || true)"
  fi

  JIT="$(jitter 60)"
  WINLAT="$(win_latency)"
}

# the collector's last samples (for the report block)
frame_stats_one() {
  local line
  line="$(perf_file_line)"
  if [ -n "$line" ]; then
    printf '%s' "$line"
  else
    echo "(no samples yet - start the collector with --collector)"
  fi
}

frame_stats() {
  local rows=""
  win_run 3 tail -4 "$PERF_LOCAL"
  rows="$(printf '%s' "$WD_OUT" | tr -d '\r' | grep -E 'pid=[0-9]+' | tail -4)"
  if [ -z "$rows" ]; then
    win_run 3 tail -4 "$PERF_FILE"
    rows="$(printf '%s' "$WD_OUT" | tr -d '\r' | grep -E 'pid=[0-9]+' | tail -4)"
  fi
  if [ -n "$rows" ]; then
    printf '%s' "$rows" | sed 's/^/                 /'
    echo ""
  else
    echo "                 (no samples yet - start the collector with --collector)"
  fi
}

print_report() {
  local label="$1" note="$2" th hs
  th="${ISL_TH:-}"; hs="${ISL_HS:-}"
  [ -z "$th" ] && th="?"; [ -z "$hs" ] && hs="?"
  echo "=== island perf report ==="
  echo "label              : $label"
  echo "when               : $(now_readable)"
  echo "machine            : $(machine_line)"
  if [ -n "$ISL_PID" ]; then
    echo "island.exe         : pid $ISL_PID, cpu $ISL_CPU% of one core ($SAMPLE s sample)"
    if [ -n "$ISL_RSS" ]; then
      echo "                     rss $(awk -v k="${ISL_RSS:-0}" 'BEGIN{printf "%.1f MB", k/1024}'), threads $th, handles $hs"
    else
      echo "                     rss ${PF_RSS:-?} MB, threads $th, handles $hs"
    fi
    echo "                     source: ${ISL_SRC:-none}"
  elif [ -z "$TASKLIST" ] && [ -z "$PF_PID" ]; then
    echo "island.exe         : Windows is not answering (C: asleep or interop wedged)"
    echo "                     click the Windows desktop to wake it, then run again"
    echo "                     OR run the collector, it does not need the interop."
    echo "                     in a WINDOWS terminal (cmd or PowerShell):"
    echo "                       powershell -NoProfile -ExecutionPolicy Bypass $COLLECTOR_CMD"
  else
    echo "island.exe         : not running"
  fi
  if [ -n "$WIN_CPU" ]; then
    echo "windows cpu load   : $WIN_CPU% (the whole Windows machine)"
  elif [ "$USE_PS" = "1" ]; then
    echo "windows cpu load   : ?% (PowerShell did not answer)"
  else
    echo "windows cpu load   : ?% (add --ps, or run the collector on Windows)"
  fi
  echo "wsl vm cpu         : ${WSL_CPU:-?}% (the Linux VM only - not your machine)"
  [ -n "$note" ] && echo "$note"
  echo "windows call time  : $(echo "$WINLAT" | awk '{printf "%s ms p50 / %s ms p95 / %s ms max (%s calls)", $1,$2,$3,$4}')"
  echo "wsl timer jitter   : $(echo "$JIT" | awk '{printf "%s ms p50 / %s ms p95 / %s ms max (%s samples)", $1,$2,$3,$4}')"
  echo "frame stats        :"
  frame_stats
  echo "tasklist raw       : ${ISL_RAW:-none}"
  echo "stats live at      : $PERF_WIN  (Windows)"
  echo "                     $PERF_LOCAL  (WSL copy, read without touching C:)"
  echo "                     $REPORT_DIR/  (saved reports + live logs)"
  echo "=== end ==="
}

save_report() {
  local label="$1" file
  mkdir -p "$REPORT_DIR"
  file="$REPORT_DIR/$( [ -n "$label" ] && echo "$label-" || echo "" )$(now_stamp).txt"
  print_report "$label" "" | tee "$file"
  echo "saved: $file"
}

compare_reports() {
  [ -f "$COMPARE_A" ] && [ -f "$COMPARE_B" ] || { echo "need two existing report files"; exit 2; }
  echo "=== island perf compare ==="
  echo "A: $COMPARE_A"
  echo "B: $COMPARE_B"
  echo ""
  paste <(grep -E '^(label|island.exe|windows cpu|wsl vm|timer jitter|call time)' "$COMPARE_A" | sed 's/^ *//; s/ *: */\t/') \
        <(grep -E '^(label|island.exe|windows cpu|wsl vm|timer jitter|call time)' "$COMPARE_B" | sed 's/^ *//; s/ *: */\t/') \
    | awk -F'\t' '{
        k1=$1; a1=$2; k2=$3; a2=$4;
        if (k1 != k2) { printf "%-22s %-34s | %s %s\n", k1, a1, k2, a2; next }
        printf "%-22s %-34s | %s\n", k1, a1, a2;
      }'
  echo ""
  echo "=== end ==="
}

# ---------- the live view ----------
LIVE_STOP=0
LIVE_HIST=""
LIVE_TICK=0
LIVE_START=0
LIVE_LOG=""
LIVE_CPU0=""
LIVE_T0=0

live_finish() {
  LIVE_STOP=1
}

sparkline() {
  local out="" v idx
  for v in $LIVE_HIST; do
    idx=$(awk -v v="$v" 'BEGIN{i=int(v/100*7+0.5); if(i<0)i=0; if(i>7)i=7; print i}')
    out="$out${SPARK[$idx]}"
  done
  echo "$out"
}

live_panel() {
  local pid rss cpu win th hs cores hist
  pid="$ISL_PID"; rss="$ISL_RSS"; cpu="$ISL_CPU"; win="$WIN_CPU"
  th="${ISL_TH:-}"; hs="${ISL_HS:-}"; cores="${WIN_CORES:-?}"
  [ -z "$th" ] && th="?"; [ -z "$hs" ] && hs="?"
  [ -z "$cpu" ] && cpu="?"
  hist="$(sparkline)"
  echo "tick $LIVE_TICK  $(now_readable)  elapsed $(elapsed_str $(( ($(ms_now) - LIVE_START) / 1000 )))"
  if [ -n "$pid" ]; then
    if [ -n "$ISL_RSS" ]; then
      echo "island    pid $pid  cpu $cpu%/core  rss $(awk -v k="${rss:-0}" 'BEGIN{printf "%.1f MB", k/1024}')  threads $th  handles $hs"
    else
      echo "island    pid $pid  cpu $cpu%/core  rss ${PF_RSS:-?} MB  threads $th  handles $hs"
    fi
    [ "$WIN_STUCK" = "1" ] && echo "          (Windows did not answer - these are the last numbers we got)"
  elif [ -z "$TASKLIST" ] && [ -z "$PF_PID" ]; then
    echo "island    Windows is not answering - click the Windows desktop to wake C:"
    echo "          (or start the collector: ./track.sh --collector)"
  else
    echo "island    not running"
  fi
  if [ "$USE_PS" = "1" ]; then
    echo "win cpu   ${win:-?}% of the machine  (${WIN_CPU_AGE:-?} s old)"
  elif [ -n "$PF_MACH" ]; then
    if [ "${PF_AGE:-0}" -gt 15 ] 2>/dev/null; then
      echo "win cpu   $PF_MACH% of the machine  (STALE - collector stopped ${PF_AGE:-?} s ago)"
    else
      echo "win cpu   $PF_MACH% of the machine  (collector sample $PF_STAMP, ${PF_AGE:-?} s old)"
    fi
  else
    echo "win cpu   (add --ps to measure it - PowerShell is slow from WSL)"
  fi
  echo "cores     $cores"
  echo "history   $hist   (0-100% of one core)"
  if [ -n "$LIVE_CPU0" ] && [ "$LIVE_T0" -gt 0 ]; then
    local el=$(( ($(ms_now) - LIVE_T0) ))
    if [ "$el" -gt 0 ]; then
      echo "avg cpu   $(awk -v a="$LIVE_CPU0" -v b="$ISL_CPU_SEC" -v t="$el" 'BEGIN{d=b-a; if(d<0)d=0; printf "%.1f", d*100000.0/t}')% of one core  (average over $((el/1000)) s - the honest number)"
    fi
  fi
  echo "win call  $(echo "$WINLAT" | awk '{printf "%s / %s / %s ms  p50/p95/max", $1,$2,$3}')"
  echo "wsl vm    ${WSL_CPU:-?}%  (the Linux VM only)"
  echo "jitter    $(echo "$JIT" | awk '{printf "%s / %s / %s ms  p50/p95/max", $1,$2,$3}')"
  if [ -z "$PF_PID" ]; then
    echo "frames    no collector samples - run ./track.sh --collector on this side"
  else
    echo "frames    $(frame_stats_one)"
  fi
}

live_mode() {
  local prev_cpu="" prev_t="" t0 t1 c0 dt cpu snap panel head_line
  WIN_CPU=""; WIN_CPU_AT=0; ISL_PID=""; ISL_RSS=""; ISL_TH=""; ISL_HS=""
  WIN_CORES=""; ISL_CPU="?"; JIT="0 0 0 0"; WINLAT="0 0 0 0"; WSL_CPU="?"
  ISL_CPU_SEC=""; LIVE_CPU0=""; LIVE_T0=0
  WIN_STUCK=0; ROW=""
  LIVE_START="$(ms_now)"
  mkdir -p "$REPORT_DIR"
  LIVE_LOG="$REPORT_DIR/live-$(now_stamp).log"
  : > "$LIVE_LOG"
  trap live_finish INT TERM
  echo "live view: one block every ${PERIOD}s. Ctrl-C to stop."
  echo "everything is also written to: $LIVE_LOG"
  [ "$REDRAW" = "1" ] && printf "$ESC[?25l"
  while [ "$LIVE_STOP" -eq 0 ]; do
    t0="$(ms_now)"
    LIVE_TICK=$((LIVE_TICK+1))
    snap="$(system_cpu_snapshot)"

    # ---- measure first, then draw ----
    # Every step below has its own deadline, so a tick always finishes.
    if [ -z "$TASKLIST" ] && [ $((LIVE_TICK % 3)) -eq 1 ]; then ensure_tasklist; fi
    # the collector is the better source - make sure it is running
    if [ -z "$PF_PID" ] && [ $((LIVE_TICK % 3)) -eq 1 ]; then
      ensure_collector
    fi

    # FIRST choice: the collector file. It is written by a script running
    # ON Windows, so reading it does not cross the WSL -> Windows boundary.
    cpu="?"
    ROW=""
    if perf_file_parse "$(perf_file_line)"; then
      ISL_PID="$PF_PID"
      ISL_RSS=""
      ISL_TH="$PF_THR"
      ISL_HS="$PF_HND"
      [ -n "$PF_MACH" ] && WIN_CPU="$PF_MACH"
      ISL_CPU="$PF_CPU"
      cpu="$PF_CPU"
      ISL_CPU_SEC="$PF_CPU"
      WIN_STUCK=0
      if [ -z "$LIVE_CPU0" ]; then LIVE_CPU0="$PF_CPU"; LIVE_T0="$(ms_now)"; fi
      PF_AGE="$(perf_file_age)"
      # the collector died? restart it rather than show numbers from last week
      if [ "${PF_AGE:-9999}" -gt 15 ] 2>/dev/null; then
        ensure_collector
        PF_AGE="$(perf_file_age)"
      fi
    else
      # SECOND choice: ask tasklist.exe directly (bounded).
      ROW="$(island_row)"
      if [ -n "$ROW" ]; then
        WIN_STUCK=0
        ISL_PID="$(printf '%s' "$ROW" | awk -F'","' '{gsub(/"/,"",$2); print $2}')"
        ISL_RSS="$(printf '%s' "$ROW" | awk -F'","' '{gsub(/"/,"",$5); gsub(/[^0-9]/,"",$5); print $5}')"
        c0="$(printf '%s' "$ROW" | awk -F'","' '{gsub(/"/,"",$8); split($8,a,":"); print a[1]*3600+a[2]*60+a[3]}')"
        ISL_CPU_SEC="$c0"
        if [ -n "$c0" ] && [ -n "$prev_cpu" ]; then
          t1="$(ms_now)"
          # dt must be in SECONDS here: the CPU time is in seconds, so
          # dividing it by milliseconds made every number 1000x too small.
          dt=$((t1-prev_t)); [ "$dt" -le 0 ] && dt=1
          cpu="$(awk -v a="$prev_cpu" -v b="$c0" -v t="$dt" 'BEGIN{d=b-a; if(d<0)d=0; printf "%.1f", d*100000.0/t}')"
        else
          cpu="?"
        fi
        prev_cpu="$c0"; prev_t="$t1"
        ISL_CPU="$cpu"
        # the average since the run started - the honest number, because the
        # CPU Time column of tasklist only has a 1 second resolution
        if [ -z "$LIVE_CPU0" ]; then LIVE_CPU0="$c0"; LIVE_T0="$t1"; fi
      else
        WIN_STUCK=1
        ISL_CPU="?"
      fi
    fi
    t1="$(ms_now)"
    case "$LIVE_HIST" in
      "") LIVE_HIST="$cpu" ;;
      *) LIVE_HIST="$cpu $LIVE_HIST" ;;
    esac
    LIVE_HIST="$(printf '%s' "$LIVE_HIST" | tr ' ' '\n' | tail -60 | tr '\n' ' ')"
    JIT="$(jitter 20)"
    WINLAT="$(win_latency 1)"
    WSL_CPU="$(wsl_cpu_between "$snap")"
    if [ "$USE_PS" = "1" ]; then
      PS_LINE="$(island_ps || true)"
      ISL_TH="${PS_LINE%%|*}"
      ISL_HS="$(printf '%s' "$PS_LINE" | cut -d'|' -f2)"
      WIN_CORES="$(printf '%s' "$PS_LINE" | cut -d'|' -f4)"
      [ -n "$PS_LINE" ] && [ -z "$ISL_RSS" ] && ISL_RSS="$(printf '%s' "$PS_LINE" | cut -d'|' -f3)"
      if [ $((LIVE_TICK % 3)) -eq 1 ] || [ -z "$WIN_CPU" ]; then
        WIN_CPU="$(win_cpu_pct || true)"
        WIN_CPU_AT="$(ms_now)"
      fi
      WIN_CPU_AGE=$(( ($(ms_now) - ${WIN_CPU_AT:-0}) / 1000 ))
    fi

    # ---- now draw the panel with real numbers ----
    panel="$(live_panel)"
    head_line="--- tick $LIVE_TICK  ($(now_readable)) ---"
    if [ "$REDRAW" = "1" ]; then
      printf "$ESC[H$ESC[J"
      printf '%s\n' "$head_line" "$panel"
    else
      printf '%s\n' "$head_line" "$panel"
    fi
    {
      printf '%s\n' "$head_line" "$panel"
    } >> "$LIVE_LOG"
    # the newest output, always on disk - read it any time with --cat
    {
      printf '%s\n' "$head_line" "$panel"
    } > "$LAST_FILE"

    t1="$(ms_now)"
    dt=$(( (PERIOD*1000) - (t1-t0) ))
    [ "$dt" -gt 0 ] && sleep "$(awk -v d="$dt" 'BEGIN{printf "%.2f", d/1000}')"
  done
  trap - INT TERM
  [ "$REDRAW" = "1" ] && printf "$ESC[?25h"
  echo ""
  print_report "live ($LIVE_TICK ticks)" "live run: $LIVE_TICK ticks, ${PERIOD}s apart" | tee "$LAST_FILE"
  {
    echo ""
    echo "=== final ==="
    print_report "live ($LIVE_TICK ticks)" ""
  } >> "$LIVE_LOG"
  if [ "$SAVE" -eq 1 ]; then
    mkdir -p "$REPORT_DIR"
    print_report "live ($LIVE_TICK ticks)" "" > "$REPORT_DIR/live-$(now_stamp).txt"
    echo "saved: $REPORT_DIR/live-$(now_stamp).txt"
  fi
  FINAL_FILE="$REPORT_DIR/live-$(now_stamp).txt"
  print_report "live ($LIVE_TICK ticks)" "" > "$FINAL_FILE"
  echo ""
  echo "the whole run is in : $LIVE_LOG"
  echo "the final numbers  : $FINAL_FILE"
  echo "read them again    : cat $FINAL_FILE"
  echo "COPY the block above (between the === lines) and paste it back."
}

if [ "$COLLECTOR" = "1" ]; then
  start_collector
  echo ""
fi

if [ "$SELFTEST" = "1" ]; then
  ensure_tasklist
  ensure_taskkill
  ensure_powershell
  echo "tasklist : ${TASKLIST:-not found}"
  echo "taskkill : ${TASKKILL:-not found}"
  echo "powershell: ${POWERSHELL:-not found}"
  echo "ps island command:"
  echo "  $PS_ISLAND"
  echo "ps load command:"
  echo "  $PS_LOAD"
  echo ""
  echo "deadline self-test (a job that never finishes must be abandoned):"
  t0="$(ms_now)"
  win_run 2 sleep 60
  t1="$(ms_now)"
  echo "  win_run 2 sleep 60 -> took $((t1-t0)) ms, timed_out=$WD_TIMED_OUT (expected ~2000 ms / 1)"
  exit 0
fi

if [ -n "$COMPARE_A" ]; then compare_reports; exit 0; fi

if [ "$DUMP" -eq 1 ]; then
  dump_mode
  exit 0
fi

if [ "$WATCH" -eq 1 ]; then
  watch_mode
  exit 0
fi

if [ "$LIVE" -eq 1 ]; then
  live_mode
  exit 0
fi

if [ "$BASELINE" -eq 1 ]; then
  echo "(measuring with the island, then without it, then starting it again)"
  measure
  WITH="$WIN_CPU"; WITH_WSL="$WSL_CPU"; WITH_ISL="$ISL_CPU"
  if [ -n "$TASKKILL" ] && [ -n "$(island_pid)" ]; then
    win_run 6 "$TASKKILL" /F /IM island.exe
    sleep 3
  fi
  measure
  WITHOUT="$WIN_CPU"; WITHOUT_WSL="$WSL_CPU"
  if [ -n "$TASKKILL" ]; then
    win_run 6 "$TASKKILL" /F /IM island.exe
    sleep 1
    win_run 8 /mnt/c/Windows/System32/cmd.exe /C start "" "C:\maddis\island.exe"
    sleep 3
  fi
  DELTA="$(awk -v a="$WITH" -v b="$WITHOUT" 'BEGIN{d=a-b; printf "%.1f", d}')"
  print_report "baseline comparison (island running)" "windows cpu with the island    : $WITH%  (the island itself $WITH_ISL% of one core)"
  print_report "baseline comparison (island stopped)" "windows cpu without the island : $WITHOUT%  ->  the island costs $DELTA% of your machine"
else
  measure
  if [ "$SAVE" -eq 1 ]; then
    save_report "$LABEL"
  else
    print_report "${LABEL:-now}" "" | tee "$LAST_FILE"
  fi
fi

echo ""
echo "COPY the block above (between the === lines) and paste it back."
