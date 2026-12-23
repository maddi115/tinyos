#!/usr/bin/env bash
# island/perf/win-start.sh - print the command that starts the collector ON Windows.
#
# Why this exists: every call that goes from WSL INTO Windows can block for
# minutes when the Windows disk is asleep. A read of a small file usually
# survives it; executing cmd.exe or tasklist.exe usually does not. So the
# collector is started by YOU, in a Windows terminal, where it is native and
# fast - and the WSL tracker only ever READS the file it writes.
#
#   ./win-start.sh          print the command to paste into a Windows terminal
#   ./win-start.sh --run    also print how to stop it

set -u

SELF_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PS1="$SELF_DIR/collect.ps1"
TXT="$SELF_DIR/island-perf.txt"

# the Windows path of a file on the WSL filesystem
win_path() {
  local p="$1" out=""
  if command -v wslpath >/dev/null 2>&1; then
    out="$(wslpath -w "$p" 2>/dev/null)"
  fi
  if [ -z "$out" ]; then
    local BS distro rel
    BS="$(printf '\134')"
    distro="${WSL_DISTRO_NAME:-}"
    if [ -n "$distro" ]; then
      rel="$(printf '%s' "${p#/}" | tr '/' '\134')"
      out="${BS}${BS}wsl.localhost${BS}${distro}${BS}${rel}"
    fi
  fi
  printf '%s' "$out"
}

PS_WIN="$(win_path "$PS1")"
TXT_WIN="$(win_path "$TXT")"

echo ""
echo "=========================================================="
echo " PASTE THIS INTO A WINDOWS TERMINAL (cmd or PowerShell)"
echo "=========================================================="
echo ""
if [ -n "$PS_WIN" ]; then
  echo "powershell -NoProfile -ExecutionPolicy Bypass -File \"$PS_WIN\" -OutFile \"C:\\maddis\\island-perf.txt\" -OutFile2 \"$TXT_WIN\""
else
  echo "powershell -NoProfile -ExecutionPolicy Bypass -File C:\\maddis\\collect.ps1"
fi
echo ""
echo "It opens a PowerShell window that prints one line per second."
echo "Leave it running. Ctrl+C in THAT window stops it."
echo ""
echo "Then, back in WSL, the tracker reads the samples:"
echo ""
echo "  cd ~/tinyos/island/perf && ./track.sh --live"
echo ""
echo "The samples also land in:"
echo "  $TXT  (WSL side - read without touching C:)"
echo "  C:\\maddis\\island-perf.txt  (Windows side)"
if [ "${1:-}" = "--run" ]; then
  echo ""
  echo "To stop the collector later, press Ctrl+C in its PowerShell window,"
  echo "or from WSL:  taskkill.exe /FI \"IMAGENAME eq powershell.exe\""
fi
echo ""
