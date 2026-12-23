@echo off
rem start-maddis-vm.bat - the REAL OS (walls on): the island + maddis-os on your real CPU through WHPX.
rem In maddis-os, type:  notify hello   and it pops up in the pill.
cd /d "%~dp0"
start "" island.exe
"C:\Program Files\qemu\qemu-system-x86_64.exe" -machine microvm -smp 2 -nographic -accel whpx -device isa-debug-exit,iobase=0xf4,iosize=0x04 -m 128M -global virtio-mmio.force-legacy=false -drive file=disk.img,if=none,format=raw,id=d0 -device virtio-blk-device,drive=d0,bus=virtio-mmio-bus.0 -serial mon:stdio -chardev socket,id=isl,host=127.0.0.1,port=4444,server=on,wait=off -device isa-serial,chardev=isl,index=1 -kernel kernel-x86.elf
