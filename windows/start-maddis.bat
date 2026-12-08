@echo off
rem start-maddis.bat - starts the island (the pill) and maddis-os, hosted: instant, no QEMU.
rem In maddis-os, type:  notify hello   and it pops up in the pill.
rem Want the real OS with walls instead? run start-maddis-vm.bat
cd /d "%~dp0"
start "" island.exe
maddis.exe %*
