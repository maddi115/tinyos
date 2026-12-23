# maddis: plain C. (The old VM version is in archive/vm.)
#
# make directory -> set up or update ~/maddis (the directory, the maddis command, the sandbox)
# make check     -> the same, then attack the sandbox to see if it holds
# make          -> ./maddis        (Ubuntu / Linux; on a Mac too, see README)
# make host-win -> maddis.exe      (Windows, built from Ubuntu)
# make island   -> island.exe      (the pill)
# make windows  -> build it all and copy it to C:\maddis, then run:  C:\maddis\start-maddis.bat
# make wipe     -> erase the disks (all your files)
.RECIPEPREFIX = >
.DEFAULT_GOAL := host

directory:
> sh foundation/install.sh
check: directory
> $${MADDIS_HOME:-$$HOME/maddis}/build/maddis check

# ---------- maddis-os: plain C, a normal program ----------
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
windows: island/island.exe maddis.exe disk.img
> mkdir -p $(WINDIR)
> cp island/island.exe maddis.exe windows/start-maddis.bat windows/start-maddis-os.bat $(WINDIR)/
> cp island/fonts/*.ttf island/fonts/LICENSE.txt $(WINDIR)/ 2>/dev/null || true   # Inter, for the island
> test -f $(WINDIR)/disk.img || cp disk.img $(WINDIR)/
> @echo "done. start the island with:  maddis island"

disk.img disk-b.img:
> dd if=/dev/zero of=$@ bs=1024 count=1024 2>/dev/null

clean:
> rm -f island/island.exe maddis maddis.exe

wipe:
> rm -f disk.img disk-b.img

.PHONY: directory check host host-win island windows clean wipe
