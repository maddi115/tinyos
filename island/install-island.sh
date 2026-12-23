#!/bin/sh
# install the island into C:\maddis (run this from WSL)
# it stops the old island first, copies island.exe and the Inter fonts, and
# then checks that the version string inside the copy really is 3.3
set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
DEST=/mnt/c/maddis
TASKKILL=/mnt/c/Windows/System32/taskkill.exe

# 1. the old island has to go, or the copy cannot happen (Windows locks the file)
if [ -x "$TASKKILL" ]; then
  "$TASKKILL" /F /IM island.exe >/dev/null 2>&1 || true
  sleep 1
fi

# 2. the folder
mkdir -p "$DEST" || { echo "FAIL: cannot reach $DEST"; exit 1; }

# 3. the program - the lock can take a moment to go, so try three times
i=1
while [ "$i" -le 3 ]; do
  if cp "$HERE/island.exe" "$DEST/island.exe" 2>/dev/null; then break; fi
  i=$((i + 1))
  [ -x "$TASKKILL" ] && "$TASKKILL" /F /IM island.exe >/dev/null 2>&1 || true
  sleep 2
done
[ -f "$DEST/island.exe" ] || { echo "FAIL: island.exe did not land in $DEST"; exit 1; }

# 4. the fonts (the island looks better with them, and they are small)
cp "$HERE"/fonts/*.ttf "$DEST/" 2>/dev/null || true
cp "$HERE"/fonts/LICENSE.txt "$DEST/" 2>/dev/null || true

# 5. did the right version land there?
V=$(tr -d '\000' < "$DEST/island.exe" | grep -a -o '3\.3' | head -1)
if [ "$V" = "3.3" ]; then
  echo "installed: C:\\maddis\\island.exe is v3.3"
  echo "now run:  C:\\maddis\\island.exe"
else
  echo "WARNING: the copy in $DEST does not say 3.3"
  exit 1
fi
