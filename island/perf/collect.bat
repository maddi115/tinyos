@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "\\wsl.localhost\Ubuntu\home\maddi\tinyos\island\perf\collect.ps1" -OutFile "C:\maddis\island-perf.txt" -OutFile2 "\\wsl.localhost\Ubuntu\home\maddi\tinyos\island\perf\island-perf.txt"
