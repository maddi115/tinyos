#!/bin/sh
# Stop the VM and move everything that belongs to it into archive/vm. Nothing is deleted.
set -eu
cd "$(dirname "$0")"
WIN="${WIN:-/mnt/c/maddis}"
A=archive/vm
if [ -e "$A" ]; then echo "archive/vm already exists - nothing to do"; exit 0; fi
[ -f .no-vm/kernel.c ] || { echo "FAIL: the .no-vm folder is missing - unpack the zip again"; exit 1; }

# 1. stop it, if it is running
KILL=/mnt/c/Windows/System32/taskkill.exe
if [ -x "$KILL" ]; then
  for q in qemu-system-x86_64.exe qemu-system-riscv64.exe; do "$KILL" /F /IM "$q" >/dev/null 2>&1 || true; done
fi
pkill -x qemu-system-x86 2>/dev/null || true
pkill -x qemu-system-ris 2>/dev/null || true

# 2. the archive keeps its own kernel.c and Makefile, so it can still be built one day
mkdir -p "$A/arch" "$A/windows"
cp kernel.c Makefile "$A/"
for f in arch/riscv arch/x86 race kernel.elf kernel-x86.elf windows/start-maddis-vm.bat; do
  if [ -e "$f" ]; then mv "$f" "$A/$f"; fi
done
cat > "$A/README.md" <<'T'
# The VM version of maddis-os (archived, not used)

An experiment: maddis-os booting on a pretend computer (QEMU), with memory walls.
The living version is plain C, in the main folder. To try this one: `make run-x86` in here.
T

# 3. the new, VM-free files
cp .no-vm/kernel.c .no-vm/Makefile .
cp .no-vm/windows/start-maddis.bat windows/
rm -r .no-vm

# 4. the copy in C:\maddis
if [ -d "$WIN" ]; then
  mkdir -p "$WIN/archive-vm"
  for f in start-maddis-vm.bat kernel-x86.elf; do
    if [ -e "$WIN/$f" ]; then mv "$WIN/$f" "$WIN/archive-vm/"; fi
  done
fi
echo "done. the VM is off and archived in ~/tinyos/archive/vm"
