#!/usr/bin/env bash
# island/perf/track.sh - the island's performance tracker (v1.5).
#
# Run it in WSL (Ubuntu). It measures island.exe running on Windows from the
# outside and prints one plain block you can copy straight back.
#
#   ./track.sh                    measure now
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
# v1.5 rule: NOTHING touches C: before the terminal has shown something.
# If the Windows drive is slow or asleep, the tracker says so instead of hanging.

set -u

# 1) the very first thing: a line on the screen, before any file is touched
echo "island perf tracker - starting at $(date '+%Y-%m-%d %H:%M:%S')"

SELF_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPORT_DIR="$SELF_DIR/reports"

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

while [ $# -gt 0 ]; do
  case "$1" in
    --label) LABEL="${2:-}"; shift 2 ;;
    --seconds) SAMPLE="${2:-5}"; shift 2 ;;
    --save) SAVE=1; shift ;;
    --baseline) BASELINE=1; shift ;;
    --live) LIVE=1; PERIOD="${2:-3}"; shift 2 ;;
    --ps) USE_PS=1; shift ;;
    --redraw) REDRAW=1; shift ;;
    --compare) COMPARE_A="$1"; COMPARE_B="${2:-}"; shift 2 ;;
    --selftest) SELFTEST=1; shift ;;
    --no-powershell) NOPOWERSHELL=1; shift ;;
    --help|-h) sed -n '2,30p' "$0" | sed 's/^# //'; exit 0 ;;
    *) echo "unknown option: $1 (try --help)"; exit 2 ;;
  esac
done

ESC="$(printf '\033')"
SPARK=(▁ ▂ ▃ ▄ ▅ ▆ ▇ █)

# ---------- every look at C: goes through a timeout ----------
# If /mnt/c is slow (Windows asleep, the disk in standby, a wedged interop),
# a plain stat can hang for minutes. Every one of them is bounded.
win_exists() {
  timeout -k 1 2 bash -c "[ -e '$1' ]" >/dev/null 2>&1
}

# ---------- where are the Windows tools? (never rely on them being on PATH) ----------
find_win() {
  for p in "$@"; do
    if win_exists "$p"; then
      if timeout -k 1 2 bash -c "[ -x '$p' ]" >/dev/null 2>&1; then
        echo "$p"; return 0
      fi
    fi
  done
  return 1
}
TASKLIST="$(find_win /mnt/c/Windows/System32/tasklist.exe /mnt/c/Windows/SysWOW64/tasklist.exe)"
TASKKILL="$(find_win /mnt/c/Windows/System32/taskkill.exe /mnt/c/Windows/SysWOW64/taskkill.exe)"
POWERSHELL="$(find_win /mnt/c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe /mnt/c/Windows/System32/powershell.exe)"
[ "$NOPOWERSHELL" = "1" ] && POWERSHELL=""

if [ -z "$TASKLIST" ]; then
  echo "WARNING: /mnt/c/Windows/System32/tasklist.exe is not answering."
  echo "         The C: drive may be asleep or the WSL interop is wedged."
  echo "         The tracker keeps trying - Windows usually wakes up."
fi

# Every call into Windows is killed hard if it hangs.
TO_TIMEOUT=3
PS_TIMEOUT=8

PS_ISLAND='$p=Get-Process -Name island -ErrorAction SilentlyContinue|Select-Object -First 1; if($p){Write-Output ($p.Threads.Count.ToString()+"|"+$p.Handles.ToString()+"|"+[int]($p.WorkingSet64/1024)+"|"+$env:NUMBER_OF_PROCESSORS)}'
PS_LOAD='$c=Get-CimInstance Win32_Processor|Measure-Object -Property LoadPercentage -Average; Write-Output ([math]::Round($c.Average,1))'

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
  [ -n "$POWERSHELL" ] || return 1
  local n=3 s=0 v i
  for i in $(seq 1 "$n"); do
    v="$(timeout -k 2 "$PS_TIMEOUT" "$POWERSHELL" -NoProfile -Command "$PS_LOAD" 2>/dev/null | tr -d '\r' | grep -E '^[0-9]+(\.[0-9]+)?$' | head -1)"
    [ -n "$v" ] && s="$(awk -v a="$s" -v b="$v" 'BEGIN{print a+b}')"
    [ "$i" -lt "$n" ] && sleep 1
  done
  awk -v s="$s" -v n="$n" 'BEGIN{if(n>0) printf "%.1f", s/n; else print ""}'
}

island_row() {
  [ -n "$TASKLIST" ] || return 1
  timeout -k 2 "$TO_TIMEOUT" "$TASKLIST" /FI "IMAGENAME eq island.exe" /FO CSV /NH /V 2>/dev/null \
    | awk -F'","' 'tolower($1) ~ /island.exe/ {print; exit}'
}

island_pid()   { island_row | awk -F'","' '{gsub(/"/,"",$2); print $2}'; }
island_rss_kb(){ island_row | awk -F'","' '{gsub(/"/,"",$5); gsub(/[^0-9]/,"",$5); print $5}'; }
island_cpu_s() {
  island_row | awk -F'","' '{gsub(/"/,"",$8); split($8,a,":"); print a[1]*3600+a[2]*60+a[3]}'
}
island_raw()   { island_row; }

island_ps() {
  [ -n "$POWERSHELL" ] || return 1
  timeout -k 2 "$PS_TIMEOUT" "$POWERSHELL" -NoProfile -Command "$PS_ISLAND" 2>/dev/null \
    | tr -d '\r' | grep -E '^[0-9]+\|[0-9]+\|[0-9]+\|[0-9]+$' | head -1
}

win_latency() {
  [ -n "$TASKLIST" ] || { echo "0 0 0 0"; return; }
  local n="${1:-8}" i t0 t1 out=""
  for i in $(seq 1 "$n"); do
    t0="$(ms_now)"
    timeout -k 2 "$TO_TIMEOUT" "$TASKLIST" /FI "IMAGENAME eq island.exe" /FO CSV /NH >/dev/null 2>&1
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

measure() {
  WSL_CPU="$(wsl_cpu_pct "$SAMPLE")"
  WIN_CPU="$(win_cpu_pct || true)"
  ISL_PID="$(island_pid)"
  ISL_RSS="$(island_rss_kb)"
  ISL_RAW="$(island_raw)"
  PS_LINE="$(island_ps || true)"
  ISL_TH="${PS_LINE%%|*}"
  ISL_HS="$(echo "$PS_LINE" | cut -d'|' -f2)"
  WIN_CORES="$(echo "$PS_LINE" | cut -d'|' -f4)"
  [ -n "$PS_LINE" ] && [ -z "$ISL_RSS" ] && ISL_RSS="$(echo "$PS_LINE" | cut -d'|' -f3)"
  local c0 c1
  c0="$(island_cpu_s)"
  if [ -n "$c0" ]; then
    sleep "$SAMPLE"
    c1="$(island_cpu_s)"
    ISL_CPU="$(awk -v a="$c0" -v b="$c1" -v t="$SAMPLE" 'BEGIN{d=b-a; if(d<0)d=0; printf "%.1f", d*100.0/t}')"
  else
    ISL_CPU="0.0"
  fi
  JIT="$(jitter 60)"
  WINLAT="$(win_latency)"
}

# the frame stats as one short line (for the live panel)
frame_stats_one() {
  local f="/mnt/c/maddis/island-perf.txt"
  if win_exists "$f"; then
    timeout -k 1 2 tail -1 "$f" 2>/dev/null
  else
    echo "(none yet - the v3 HUD lands in Stage A)"
  fi
}

frame_stats() {
  local f="/mnt/c/maddis/island-perf.txt"
  if win_exists "$f"; then
    timeout -k 1 2 tail -4 "$f" 2>/dev/null | sed 's/^/                 /'
  else
    echo "                 (none yet - the v3 HUD lands in Stage A)"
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
    echo "                     rss $(awk -v k="${ISL_RSS:-0}" 'BEGIN{printf "%.1f MB", k/1024}'), threads $th, handles $hs"
  else
    echo "island.exe         : not running (or Windows is not answering)"
  fi
  echo "windows cpu load   : ${WIN_CPU:-?}% (the whole Windows machine)"
  echo "wsl vm cpu         : ${WSL_CPU:-?}% (the Linux VM only - not your machine)"
  [ -n "$note" ] && echo "$note"
  echo "windows call time  : $(echo "$WINLAT" | awk '{printf "%s ms p50 / %s ms p95 / %s ms max (%s calls)", $1,$2,$3,$4}')"
  echo "wsl timer jitter   : $(echo "$JIT" | awk '{printf "%s ms p50 / %s ms p95 / %s ms max (%s samples)", $1,$2,$3,$4}')"
  echo "frame stats        :"
  frame_stats
  echo "tasklist raw       : ${ISL_RAW:-none}"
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
  paste <(grep -E '^(label|island.exe|windows cpu|wsl vm|timer jitter|call time)' "$COMPARE_A" | sed 's/ *: */: /') \
        <(grep -E '^(label|island.exe|windows cpu|wsl vm|timer jitter|call time)' "$COMPARE_B" | sed 's/ *: */: /') \
    | awk -F'\t' '{printf "%-24s | %-30s | %s\n", $1, $2, $4}'
  echo "=== end ==="
}

# ---------- the live view ----------
LIVE_STOP=0
LIVE_HIST=""
LIVE_TICK=0
LIVE_START=0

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
    echo "island    pid $pid  cpu $cpu%/core  rss $(awk -v k="${rss:-0}" 'BEGIN{printf "%.1f MB", k/1024}')  threads $th  handles $hs"
    [ "$WIN_STUCK" = "1" ] && echo "          (Windows did not answer - these are the last numbers we got)"
  else
    echo "island    not running (or Windows is not answering)"
  fi
  if [ "$USE_PS" = "1" ]; then
    echo "win cpu   ${win:-?}% of the machine  (${WIN_CPU_AGE:-?} s old)"
  else
    echo "win cpu   (add --ps to measure it - PowerShell is slow from WSL)"
  fi
  echo "cores     $cores"
  echo "history   $hist   (0-100% of one core)"
  echo "win call  $(echo "$WINLAT" | awk '{printf "%s / %s / %s ms  p50/p95/max", $1,$2,$3}')"
  echo "wsl vm    ${WSL_CPU:-?}%  (the Linux VM only)"
  echo "jitter    $(echo "$JIT" | awk '{printf "%s / %s / %s ms  p50/p95/max", $1,$2,$3}')"
  echo "frames    $(frame_stats_one)"
}

live_mode() {
  local prev_cpu="" prev_t="" t0 t1 c0 dt cpu snap
  WIN_CPU=""; WIN_CPU_AT=0; ISL_PID=""; ISL_RSS=""; ISL_TH=""; ISL_HS=""
  WIN_CORES=""; ISL_CPU="?"; JIT="0 0 0 0"; WINLAT="0 0 0 0"; WSL_CPU="?"
  WIN_STUCK=0; ROW=""
  LIVE_START="$(ms_now)"
  trap live_finish INT TERM
  echo "live view: one block every ${PERIOD}s. Ctrl-C to stop."
  [ "$REDRAW" = "1" ] && printf "$ESC[?25l"
  while [ "$LIVE_STOP" -eq 0 ]; do
    t0="$(ms_now)"
    LIVE_TICK=$((LIVE_TICK+1))
    snap="$(system_cpu_snapshot)"
    if [ "$REDRAW" = "1" ]; then
      printf "$ESC[H$ESC[J"
      live_panel
    else
      echo "--- tick $LIVE_TICK  ($(now_readable)) ---"
      live_panel
    fi
    ROW="$(island_row)"
    if [ -n "$ROW" ]; then
      WIN_STUCK=0
      ISL_PID="$(echo "$ROW" | awk -F'","' '{gsub(/"/,"",$2); print $2}')"
      ISL_RSS="$(echo "$ROW" | awk -F'","' '{gsub(/"/,"",$5); gsub(/[^0-9]/,"",$5); print $5}')"
      c0="$(echo "$ROW" | awk -F'","' '{gsub(/"/,"",$8); split($8,a,":"); print a[1]*3600+a[2]*60+a[3]}')"
    else
      WIN_STUCK=1
      c0=""
    fi
    t1="$(ms_now)"
    if [ -n "$c0" ] && [ -n "$prev_cpu" ]; then
      dt=$((t1-prev_t)); [ "$dt" -le 0 ] && dt=1
      cpu="$(awk -v a="$prev_cpu" -v b="$c0" -v t="$dt" 'BEGIN{d=b-a; if(d<0)d=0; printf "%.1f", d*100.0/t}')"
    else
      cpu="?"
    fi
    ISL_CPU="$cpu"
    prev_cpu="$c0"; prev_t="$t1"
    case "$LIVE_HIST" in
      "") LIVE_HIST="$cpu" ;;
      *) LIVE_HIST="$cpu $LIVE_HIST" ;;
    esac
    LIVE_HIST="$(echo "$LIVE_HIST" | tr ' ' '\n' | tail -60 | tr '\n' ' ')"
    JIT="$(jitter 20)"
    WINLAT="$(win_latency 2)"
    WSL_CPU="$(wsl_cpu_between "$snap")"
    if [ "$USE_PS" = "1" ]; then
      PS_LINE="$(island_ps || true)"
      ISL_TH="${PS_LINE%%|*}"
      ISL_HS="$(echo "$PS_LINE" | cut -d'|' -f2)"
      WIN_CORES="$(echo "$PS_LINE" | cut -d'|' -f4)"
      [ -n "$PS_LINE" ] && [ -z "$ISL_RSS" ] && ISL_RSS="$(echo "$PS_LINE" | cut -d'|' -f3)"
      if [ $((LIVE_TICK % 3)) -eq 1 ] || [ -z "$WIN_CPU" ]; then
        WIN_CPU="$(win_cpu_pct || true)"
        WIN_CPU_AT="$(ms_now)"
      fi
      WIN_CPU_AGE=$(( ($(ms_now) - ${WIN_CPU_AT:-0}) / 1000 ))
    fi
    t1="$(ms_now)"
    dt=$(( (PERIOD*1000) - (t1-t0) ))
    [ "$dt" -gt 0 ] && sleep "$(awk -v d="$dt" 'BEGIN{printf "%.2f", d/1000}')"
  done
  trap - INT TERM
  [ "$REDRAW" = "1" ] && printf "$ESC[?25h"
  echo ""
  print_report "live ($LIVE_TICK ticks)" "live run: $LIVE_TICK ticks, ${PERIOD}s apart"
  if [ "$SAVE" -eq 1 ]; then
    mkdir -p "$REPORT_DIR"
    print_report "live ($LIVE_TICK ticks)" "" > "$REPORT_DIR/live-$(now_stamp).txt"
    echo "saved: $REPORT_DIR/live-$(now_stamp).txt"
  fi
  echo ""
  echo "COPY the block above (between the === lines) and paste it back."
}

if [ "$SELFTEST" = "1" ]; then
  echo "tasklist : ${TASKLIST:-not found}"
  echo "taskkill : ${TASKKILL:-not found}"
  echo "powershell: ${POWERSHELL:-not found}"
  echo "ps island command:"
  echo "  $PS_ISLAND"
  echo "ps load command:"
  echo "  $PS_LOAD"
  exit 0
fi

if [ -n "$COMPARE_A" ]; then compare_reports; exit 0; fi

if [ "$LIVE" -eq 1 ]; then
  live_mode
  exit 0
fi

if [ "$BASELINE" -eq 1 ]; then
  echo "(measuring with the island, then without it, then starting it again)"
  measure
  WITH="$WIN_CPU"; WITH_WSL="$WSL_CPU"; WITH_ISL="$ISL_CPU"
  if [ -n "$TASKKILL" ] && [ -n "$(island_pid)" ]; then
    timeout -k 2 5 "$TASKKILL" /F /IM island.exe >/dev/null 2>&1 || true
    sleep 3
  fi
  measure
  WITHOUT="$WIN_CPU"; WITHOUT_WSL="$WSL_CPU"
  if [ -n "$TASKKILL" ]; then
    timeout -k 2 5 "$TASKKILL" /F /IM island.exe >/dev/null 2>&1 || true
    sleep 1
    /mnt/c/Windows/System32/cmd.exe /C start "" "C:\maddis\island.exe" >/dev/null 2>&1 || true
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
    print_report "${LABEL:-now}" ""
  fi
fi

echo ""
echo "COPY the block above (between the === lines) and paste it back."
