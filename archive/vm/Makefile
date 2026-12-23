# RISC-V (emulated on your PC):
# make        -> build maddis-os
# make run    -> start it (files are saved in disk.img)
# make race   -> real Linux runs the same speed test
# make a      -> window A, with a network cable to window B (start this first)
# make b      -> window B (in a second Ubuntu window), connects to window A
#
# x86_64 (full speed on your PC if KVM works, otherwise emulated):
# make x86      -> build the x86 version
# make run-x86  -> start it (same disk.img, same files)
# make a-x86 / make b-x86 -> two x86 windows talking to each other
#
# Hosted (maddis-os as a normal program: any terminal, full speed, no QEMU):
# make host     -> ./maddis        (Ubuntu / Linux; on a Mac too, see README)
# make host-win -> maddis.exe      (Windows, built from Ubuntu)
#
# Windows (the pill + maddis-os together):
# make windows  -> build everything and copy it to C:\maddis
#                  then in PowerShell:  C:\maddis\start-maddis.bat      (hosted, starts instantly)
#                                  or:  C:\maddis\start-maddis-vm.bat   (the real OS, walls on, via WHPX)
#
# make wipe   -> erase the disks (all your files)
.RECIPEPREFIX = >

# ---------- RISC-V ----------
CC = riscv64-unknown-elf-gcc
CFLAGS = -march=rv64imac_zicsr -mabi=lp64 -mcmodel=medany -ffreestanding -nostdlib -O2 -msmall-data-limit=0 -Wall -Wl,--no-warn-rwx-segments
QEMU = qemu-system-riscv64 -machine virt -smp 2 -nographic

# ---------- x86_64 ----------
CC86 = gcc
CFLAGS86 = -m64 -ffreestanding -nostdlib -O2 -Wall -fno-pie -no-pie -static \
  -fno-stack-protector -fcf-protection=none -mno-red-zone -mgeneral-regs-only \
  -fno-asynchronous-unwind-tables -fno-tree-loop-distribute-patterns \
  -Wl,--build-id=none -Wl,-z,max-page-size=4096 -Wl,--no-warn-rwx-segments
# KVM = your real CPU runs maddis-os directly (full speed). Used only if it really works:
# /dev/kvm must be usable AND the CPU must show its virtualization flag (vmx = Intel, svm = AMD).
# (On Windows 10, WSL can have /dev/kvm but no flag, so KVM can't start there.)
ACCEL = $(shell test -w /dev/kvm && grep -qE 'vmx|svm' /proc/cpuinfo && echo "-accel kvm -cpu host" || echo "-accel tcg")
# ISLAND = a second serial port (COM2) on localhost:4444 for island.exe (the pill on your screen)
ISLAND = -serial mon:stdio -chardev socket,id=isl,host=127.0.0.1,port=4444,server=on,wait=off -device isa-serial,chardev=isl,index=1
QEMU86 = qemu-system-x86_64 -machine microvm -smp 2 -nographic $(ACCEL) -device isa-debug-exit,iobase=0xf4,iosize=0x04

# ---------- shared ----------
NET_A = -netdev stream,id=n0,server=on,addr.type=inet,addr.host=127.0.0.1,addr.port=4321 -device virtio-net-device,netdev=n0,bus=virtio-mmio-bus.1
NET_B = -netdev stream,id=n0,server=off,addr.type=inet,addr.host=127.0.0.1,addr.port=4321 -device virtio-net-device,netdev=n0,bus=virtio-mmio-bus.1
DISK_B = -global virtio-mmio.force-legacy=false -drive file=disk-b.img,if=none,format=raw,id=d0 -device virtio-blk-device,drive=d0,bus=virtio-mmio-bus.0
DISK = -global virtio-mmio.force-legacy=false -drive file=disk.img,if=none,format=raw,id=d0 -device virtio-blk-device,drive=d0,bus=virtio-mmio-bus.0

kernel.elf: arch/riscv/start.S kernel.c arch/riscv/arch.h arch/riscv/kernel.ld
> $(CC) $(CFLAGS) -Iarch/riscv -T arch/riscv/kernel.ld arch/riscv/start.S kernel.c -o kernel.elf

kernel-x86.elf: arch/x86/start.S kernel.c arch/x86/arch.h arch/x86/kernel.ld
> $(CC86) $(CFLAGS86) -Iarch/x86 -T arch/x86/kernel.ld arch/x86/start.S kernel.c -o kernel-x86.elf

x86: kernel-x86.elf

# ---------- hosted: maddis-os as a normal program ----------
HOST_SRC = kernel.c arch/host/host.c arch/host/arch.h
HOSTFLAGS = -O2 -Wall -fno-builtin -Iarch/host
maddis: $(HOST_SRC)
> gcc $(HOSTFLAGS) kernel.c arch/host/host.c -o maddis -lpthread

maddis.exe: $(HOST_SRC)
> x86_64-w64-mingw32-gcc $(HOSTFLAGS) -s kernel.c arch/host/host.c -o maddis.exe -lws2_32 -lwinmm

host: maddis
host-win: maddis.exe

# ---------- the island (a Windows program, built from Ubuntu) ----------
island/island.exe: island/island.c island/panel.c island/actions.c island/preview.c island/pvstate.c island/menu.c island/draw.c island/oledrag.c island/gesture.c island/island.h island/pvstate.h island/gesture.h
> x86_64-w64-mingw32-gcc -O2 -s island/island.c island/panel.c island/actions.c island/preview.c island/pvstate.c island/menu.c island/draw.c island/oledrag.c island/gesture.c -o island/island.exe -mwindows -lgdi32 -lws2_32 -lgdiplus -lshell32 -lole32

island: island/island.exe

WINDIR = /mnt/c/maddis
windows: kernel-x86.elf island/island.exe maddis.exe disk.img
> mkdir -p $(WINDIR)
> cp kernel-x86.elf island/island.exe maddis.exe windows/start-maddis.bat windows/start-maddis-vm.bat $(WINDIR)/
> cp island/fonts/*.ttf island/fonts/LICENSE.txt $(WINDIR)/ 2>/dev/null || true   # Inter, for the island
> test -f $(WINDIR)/disk.img || cp disk.img $(WINDIR)/
> @echo "done. in PowerShell run:  C:\\maddis\\start-maddis.bat"

disk.img disk-b.img:
> dd if=/dev/zero of=$@ bs=1024 count=1024 2>/dev/null

run: kernel.elf disk.img
> $(QEMU) -m 128M -bios none $(DISK) -kernel kernel.elf

a: kernel.elf disk.img
> $(QEMU) -m 128M -bios none $(DISK) $(NET_A) -kernel kernel.elf

b: kernel.elf disk-b.img
> $(QEMU) -m 128M -bios none $(DISK_B) $(NET_B) -kernel kernel.elf

# (the "|| true" is because QEMU's power-off port always reports an odd exit number)
run-x86: kernel-x86.elf disk.img
> @echo "speed: $(ACCEL)"
> $(QEMU86) -m 128M $(DISK) $(ISLAND) -kernel kernel-x86.elf || true

a-x86: kernel-x86.elf disk.img
> $(QEMU86) -m 128M $(DISK) $(NET_A) $(ISLAND) -kernel kernel-x86.elf || true

b-x86: kernel-x86.elf disk-b.img
> $(QEMU86) -m 128M $(DISK_B) $(NET_B) -kernel kernel-x86.elf || true

race:
> $(QEMU) -m 256M -kernel race/linux-Image -initrd race/race-initrd.gz -append "console=ttyS0 quiet"

clean:
> rm -f kernel.elf kernel-x86.elf island/island.exe maddis maddis.exe

wipe:
> rm -f disk.img disk-b.img

.PHONY: run a b x86 run-x86 a-x86 b-x86 host host-win island windows clean race wipe
