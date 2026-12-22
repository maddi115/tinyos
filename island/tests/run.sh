#!/bin/sh
# Run the island's logic tests on Linux.
#
# The island is a Windows program, but its decisions - the paging, the hit-testing, the
# selection, the preview card's rules and the hand-off between the background thread and
# the UI - are plain C with no Windows in them. This compiles the REAL source files and
# checks those decisions.
#
#   ./run.sh
#
# Needs: gcc, python3. No libraries, no Windows.
set -e
cd "$(dirname "$0")"

python3 extend.py                                    # rebuild test.c from the real sources
gcc -O1 -w -I.. -o test test.c ../pvstate.c ../gesture.c   # these two are compiled as the REAL files
./test
