#!/usr/bin/env bash
# island/perf/track.sh - the island's performance tracker.
#
# Run it in WSL (Ubuntu). It looks at island.exe running on Windows from the
# outside and prints one plain block you can copy straight back to me.
#
#   ./track.sh                    measure now
#   ./track.sh --label before     label the report
#   ./track.sh --save             also write it to island/perf/reports/
#   ./track.sh --baseline         measure with the island, then without it,
#                                 then start it again: "what does it cost my machine"
#   ./track.sh --seconds 10       longer sample (default 5)
#   ./track.sh --compare a.txt b.txt   compare two saved reports
#
# It needs no extra tools: tasklist.exe comes with Windows, and PowerShell is
# used for the thread/handle count when it can be found (otherwise those two
# numbers are simply left out).

set -u

SELF_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPORT_DIR="$SELF_DIR/reports"

LABEL=""
SAMPLE=5
SAVE=0
BASELINE=0
COMPARE_A=""
COMPARE_B=""

while [ $# -gt 0 ]; do
  case "$1" in
    --label) LABEL="${2:-}"; shift 2 ;;
    --seconds) SAMPLE="${2:-5}"; shift 2 ;;
    --save) SAVE=1; shift ;;
    --baseline) BASELINE=1; shift ;;
    --compare) COMPARE_A="$1"; COMPARE_B="${2:-}"; shift 2 ;;
    --help|-h) sed -n '2,20p' "$0" | sed 's/^# //'; exit 0 ;;
    *) echo "unknown option: $1 (try --help)"; exit 2 ;;
  esac
done

# ---------- where are the Windows tools? (never rely on them being on PATH) ----------
find_win() {
  for p in "$@"; do
    [ -x "$p" ] && { echo "$p"; return 0; }
  done
  return 1
}
TASKLIST="$(find_win /mnt/c/Windows/System32/tasklist.exe /mnt/c/Windows/SysWOW64/tasklist.exe)"
TASKKILL="$(find_win /mnt/c/Windows/System32/taskkill.exe /mnt/c/Windows/SysWOW64/taskkill.exe)"
POWERSHELL="$(find_win /mnt/c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe /mnt/c/Windows/System32/powershell.exe)"

# ---------- small helpers ----------
now_stamp() { date +%Y-%m-%d_%H%M; }
now_readable() { date '+%Y-%m-%d %H:%M:%S'; }
ms_now() { date +%s%3N 2>/dev/null || echo 0; }

system_cpu_snapshot() {
  awk '/^cpu /{t=0;i=0; for(n=2;n<=NF;n++){t+=$n; if(n==4||n==5) i+=$n} print t, i}' /proc/stat
}

system_cpu_pct() {
  local a b t1 i1 t2 i2 dt di
  a="$(system_cpu_snapshot)"; sleep "$1"; b="$(system_cpu_snapshot)"
  t1="${a%% *}"; i1="${a##* }"; t2="${b%% *}"; i2="${b##* }"
  dt=$((t2-t1)); di=$((i2-i1))
  [ "$dt" -le 0 ] && { echo 0; return; }
  awk -v dt="$dt" -v di="$di" 'BEGIN{p=(dt-di)*100.0/dt; printf "%.1f", p}'
}

island_row() {
  [ -n "$TASKLIST" ] || return 1
  "$TASKLIST" /FI "IMAGENAME eq island.exe" /FO CSV /NH /V 2>/dev/null \
    | awk -F'","' 'tolower($1) ~ /island.exe/ {print; exit}'
}

island_pid()   { island_row | awk -F'","' '{gsub(/"/,"",$2); print $2}'; }
island_rss_kb(){ island_row | awk -F'","' '{gsub(/"/,"",$5); gsub(/[^0-9]/,"",$5); print $5}'; }
island_cpu_s() {
  island_row | awk -F'","' '{gsub(/"/,"",$8); split($8,a,":"); print a[1]*3600+a[2]*60+a[3]}'
}
# one PowerShell call for all three numbers (calling Windows from WSL is slow,
# so it is done once, not three times)
island_ps() {
  [ -n "$POWERSHELL" ] || return 1
  "$POWERSHELL" -NoProfile -Command \
    "$p = Get-Process -Name island -ErrorAction SilentlyContinue | Select-Object -First 1; if ($p) { '{0}|{1}|{2}' -f $p.Threads.Count, $p.Handles, [int]($p.WorkingSet64/1024) }" \
    2>/dev/null | tr -d '\r' | grep -E '^[0-9]+\|[0-9]+\|[0-9]+$' | head -1
}
jitter() {
  local n=60 i t0 t1 out=""
  for i in $(seq 1 "$n"); do
    t0="$(ms_now)"; sleep 0.016; t1="$(ms_now)"
    out="$out $((t1-t0))"
  done
  echo "$out" | tr ' ' '\n' | grep -E '^[0-9]+$' | sort -n | awk '
    {a[NR]=$1}
    END{
      if(NR==0){print "0 0 0 0"; exit}
      printf "%d %d %d %d", a[int((NR-1)*0.50)+1], a[int((NR-1)*0.95)+1], a[NR], NR
    }'
}

machine_line() {
  local ncpu mem
  ncpu="$(nproc 2>/dev/null || echo '?')"
  mem="$(awk '/MemAvailable/{printf "%.1f GB", $2/1048576}' /proc/meminfo 2>/dev/null)"
  echo "$ncpu vCPU, load $(cut -d' ' -f1-3 /proc/loadavg 2>/dev/null), mem avail $mem"
}

measure() {
  SYS_CPU="$(system_cpu_pct "$SAMPLE")"
  ISL_PID="$(island_pid)"
  ISL_RSS="$(island_rss_kb)"
  PS_LINE="$(island_ps || true)"
  ISL_TH="${PS_LINE%%|*}"
  ISL_HS="$(echo "$PS_LINE" | cut -d'|' -f2)"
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
  JIT="$(jitter)"
}

frame_stats() {
  local f="/mnt/c/maddis/island-perf.txt"
  if [ -f "$f" ]; then
    tail -6 "$f" | sed 's/^/                 /'
  else
    echo "                 (none yet - the v3 HUD lands in Stage A)"
  fi
}

print_report() {
  local label="$1" note="$2" th hs
  th="${ISL_TH:-?}"; hs="${ISL_HS:-?}"
  [ -z "$ISL_TH" ] && th="?"; [ -z "$ISL_HS" ] && hs="?"
  echo "=== island perf report ==="
  echo "label              : $label"
  echo "when               : $(now_readable)"
  echo "machine            : $(machine_line)"
  if [ -n "$ISL_PID" ]; then
    echo "island.exe         : pid $ISL_PID, cpu $ISL_CPU% of one core ($SAMPLE s sample)"
    echo "                     rss $(awk -v k="$ISL_RSS" 'BEGIN{printf "%.1f MB", k/1024}'), threads $th, handles $hs"
  else
    echo "island.exe         : not running (no Windows island found from here)"
  fi
  echo "system cpu         : $SYS_CPU% busy during the sample"
  [ -n "$note" ] && echo "$note"
  echo "timer jitter       : $(echo "$JIT" | awk '{printf "%s ms p50 / %s ms p95 / %s ms max (%s samples)", $1,$2,$3,$4}')"
  echo "frame stats        :"
  frame_stats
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
  paste <(grep -E '^(label|island.exe|system cpu|timer jitter)' "$COMPARE_A" | sed 's/ *: */: /') \
        <(grep -E '^(label|island.exe|system cpu|timer jitter)' "$COMPARE_B" | sed 's/ *: */: /') \
    | awk -F'\t' '{printf "%-30s | %-32s | %s\n", $1, $2, $4}'
  echo "=== end ==="
}

if [ -n "$COMPARE_A" ]; then compare_reports; exit 0; fi

if [ "$BASELINE" -eq 1 ]; then
  echo "(measuring with the island, then without it, then starting it again)"
  measure
  WITH="$SYS_CPU"; WITH_ISL="$ISL_CPU"
  if [ -n "$TASKKILL" ] && [ -n "$(island_pid)" ]; then
    "$TASKKILL" /F /IM island.exe >/dev/null 2>&1 || true
    sleep 2
  fi
  measure
  WITHOUT="$SYS_CPU"
  if [ -n "$TASKKILL" ]; then
    "$TASKKILL" /F /IM island.exe >/dev/null 2>&1 || true
    sleep 1
    /mnt/c/Windows/System32/cmd.exe /C start "" "C:\maddis\island.exe" >/dev/null 2>&1 || true
    sleep 2
  fi
  DELTA="$(awk -v a="$WITH" -v b="$WITHOUT" 'BEGIN{d=a-b; if(d<0)d=0; printf "%.1f", d}')"
  print_report "baseline comparison" "system cpu without the island : $WITHOUT%   -> the island costs $DELTA% of the machine"
  print_report "baseline comparison (island running)" "system cpu with the island    : $WITH% (the island itself $WITH_ISL% of one core)"
else
  measure
  if [ "$SAVE" -eq 1 ]; then
    save_report "$LABEL"
  else
    print_report "${LABEL:-now}" ""
  fi
fi

echo ""
echo "COPY THE BLOCK ABOVE (between === island perf report === and === end ===) AND PASTE IT BACK."
