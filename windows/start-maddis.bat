@echo off
rem start-maddis.bat - starts the island, and opens your Ubuntu terminal in ~/maddis, in neon blue.
cd /d "%~dp0"
start "" island.exe
wsl.exe -e bash -lic "cd ~/maddis; exec bash"
