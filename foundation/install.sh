#!/bin/sh
# install.sh - set up (or update) your maddis directory. Run it from Ubuntu.
#
# It only ever replaces core/ and the maddis program. Your apps, guests, files and answers
# are never touched.
set -eu
cd "$(dirname "$0")"
M="${MADDIS_HOME:-$HOME/maddis}"

command -v gcc >/dev/null || { echo "gcc is missing. install it with:  sudo apt install -y gcc"; exit 1; }
if [ -e "$M" ] && [ ! -d "$M/core" ] && [ -n "$(ls -A "$M" 2>/dev/null)" ]; then
  echo "there is already something else at $M, so I stopped. nothing was changed."; exit 1
fi

mkdir -p "$M/apps" "$M/guests" "$M/allowed" "$M/files" "$M/build/apps" "$M/build/guests" "$M/build/run"
rm -rf "$M/core.new"
cp -r core "$M/core.new"
gcc -O2 -Wall -std=gnu17 "$M/core.new/main.c" "$M/core.new/run.c" "$M/core.new/box.c" -o "$M/build/maddis.new"
rm -rf "$M/core"
mv "$M/core.new" "$M/core"
mv "$M/build/maddis.new" "$M/build/maddis"

# the starter apps, only if you don't have one with that name
for a in starter/apps/* starter/guests/*; do
  to="$M/${a#starter/}"
  [ -e "$to" ] || cp -r "$a" "$to"
done

# the files you made in the old maddis-os prompt, copied out once
for disk in /mnt/c/maddis/disk.img ../disk.img; do
  if [ -f "$disk" ] && [ ! -e "$M/files/from-maddis-os" ] && command -v python3 >/dev/null; then
    python3 import-disk.py "$disk" "$M/files/from-maddis-os" || true
  fi
done

# so you can type maddis from anywhere
mkdir -p "$HOME/.local/bin"
ln -sf "$M/build/maddis" "$HOME/.local/bin/maddis"
case ":$PATH:" in
  *":$HOME/.local/bin:"*) ;;
  *) grep -qs 'local/bin.*# maddis' "$HOME/.bashrc" ||
       printf '\nexport PATH="$HOME/.local/bin:$PATH"  # maddis\n' >> "$HOME/.bashrc"
     echo "added one line to ~/.bashrc, so new terminals know the maddis command." ;;
esac
# neon blue while you are in the directory
if ! grep -qs '# maddis blue' "$HOME/.bashrc"; then
  printf '[ -f "%s/core/shell.sh" ] && . "%s/core/shell.sh"  # maddis blue\n' "$M" "$M" >> "$HOME/.bashrc"
  echo "added one line to ~/.bashrc, so your prompt turns blue inside $M."
fi
echo "installed: $M"
