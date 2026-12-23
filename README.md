# maddis-os

A tiny operating system design, written in plain C, that you can run like a normal program.
It comes with **the island**: a small pill at the top of your Windows screen.

---

## Start it

From Ubuntu:

```
cd /mnt/c/maddis && cmd.exe /c start-maddis.bat
```

Or double-click `C:\maddis\start-maddis.bat` in Windows.

Two things open:

1. **The island**: the pill at the top of your screen.
2. **maddis-os**: a prompt that says `maddis-os />`.

Try these:

```
help
how
write a.txt hello
ls
notify hello
```

**Turn it off:** type `exit` (or press Ctrl+C twice). For the island: right-click it, then **Quit**.
Your files stay saved.

---

## After you change the code

1. Type `exit` in maddis-os.
2. Run this in Ubuntu:

```
cd ~/tinyos && make windows
```

3. Start it again.

If it says `Permission denied`, maddis-os or the island is still open. Close both and try again.

First time only, install the compilers:

```
sudo apt install -y build-essential gcc-mingw-w64-x86-64
```

---

## How it works

```
        YOU
         |  keyboard + screen
         v
  +----------------+                  +----------------+
  |  THE OS        |  <-- MAILBOX --  |  THE APP       |
  |  thread 0      |     (shared      |  thread 1      |
  |                |      memory)     |                |
  |  files         |                  |  does its work |
  |  network       |                  |  leaves notes  |
  |  commands      |  -- answers -->  |  for the OS    |
  +----------------+                  +----------------+
         |
         |  localhost:4444
         v
    THE ISLAND (island.exe)
```

1. `maddis.exe` starts **two threads**: one is the OS, one is the app.
2. The OS thread goes around a loop: any notes from the app? any network messages? any keys?
3. When the app needs something, like saving a file, it leaves a note in the **mailbox**.
4. The OS picks up the note, does the job, and leaves an answer.
5. When nothing happens for a while, both threads rest, so your PC stays fast.

Type `how` inside maddis-os to see this with live counts.

---

## The Jonathan Blow idea

Jonathan Blow is a game developer who says operating systems have too many layers, and were
not designed for computers with many cores. He has not published a full design.
**maddis-os is our own try at building on those ideas.**

| Idea | In maddis-os | Where to look |
|---|---|---|
| Give the OS its own core | **Partly.** It has its own thread. Windows picks the core. | `kmain()` in `kernel.c` |
| Apps leave notes, instead of stopping to call the OS | **Yes**, between our app and our OS | `mailbox`, `filebox` in `kernel.c` |
| Fewer layers | **Partly.** Ours are few, but Windows is still underneath. | `arch/host/host.c` |
| No outside libraries | **Yes** in `kernel.c`. `host.c` uses only what Windows or Linux comes with. | `arch/host/host.c` |
| Many apps on many cores | **Not yet.** One app, and its jobs are built in. | `app_main()` in `kernel.c` |

**Good to know:** the commands you type (`ls`, `write`, `cat`) run inside the OS itself, so they don't
use the mailbox. To watch the mailbox work, type `run 5`, `appfiles` or `speedtest`.

`speedtest` sends 200,000 numbers two ways: one trip into Windows for each number, and through the
mailbox. It prints both times.

Two more ideas it follows:

- **Terry Davis (TempleOS):** one person should be able to read the whole OS.
- **Small files should be cheap:** a file is just a name and its bytes.

---

## Is it a real OS?

**Not in the strict sense.** It has the parts of one (a shell, files, messages, networking), but
Windows or Linux runs underneath and handles the screen, the disk and the network card.

There used to be a version that booted by itself on a pretend computer (a VM). It was an experiment.
It is kept in `archive/vm` and nothing here uses it.

---

## The files in this project

```
tinyos/
|-- kernel.c            the whole OS: commands, files, mailboxes, messages
|-- arch/host/
|   |-- host.c          everything borrowed from Windows, Linux or Mac
|   `-- arch.h          connects kernel.c to host.c
|-- island/             the pill (its own guide: island/ARCHITECTURE.md)
|-- windows/            start-maddis.bat
|-- Makefile            how it all gets built
|-- disk.img            saved files, when you run ./maddis in Ubuntu
|-- contextforagents.md rules for AI helpers
`-- archive/vm/         the old VM experiment, not used
```

To understand the OS, read `kernel.c` in this order: `THE MAILBOX`, `FILES THROUGH THE MAILBOX`,
`app_main`, `kmain`.

---

## Commands

| Type this | What it does |
|---|---|
| `help` | show all commands |
| `how` | how maddis-os works, in one picture |
| `ls` | list your files |
| `tree` | show all your files and folders |
| `write a.txt hi` | make a file |
| `write a.txt` | type or paste many lines, then a line with just `.` |
| `cat a.txt` | show a file |
| `rm a.txt` | delete a file for good |
| `mkdir notes` | make a folder |
| `cd notes` | go into a folder (`cd ..` to go back) |
| `pwd` | show which folder you're in |
| `size` | how many bytes everything uses |
| `notify hi` | show a message on the island |
| `send hi` | message the other maddis-os window |
| `sendfile a.txt` | send it a file |
| `net` | network status |
| `cores` | what the OS and the app are doing |
| `run 5` | the app sends 5 notes through the mailbox |
| `appfiles` | the app saves and reads a file through the mailbox |
| `speedtest` | Windows calls against the mailbox |
| `bytes hi` | see letters as on/off switches |
| `echo hi` | print what you type |
| `clear` | clean the screen |
| `whoami`, `uname` | who you are, what this is |
| `exit` | turn it off |

`ls` and `tree` show the files **inside maddis-os**. They don't show this project's code or your
Windows files.

---

## Where your files are saved

Everything is in one file called `disk.img`, in the folder you start maddis-os from:

- Started from Windows: `C:\maddis\disk.img`
- Started with `./maddis` in Ubuntu: `~/tinyos/disk.img`

These are **two separate disks**. `make windows` never overwrites the one in `C:\maddis`.
`make wipe` erases the ones in `~/tinyos`.

---

## Chat between two windows

```
./maddis a          window A, start this first
./maddis b          window B, has its own disk
```

Then type `send hello` in either one.

For another PC on your network, add its address: `./maddis a 192.168.1.20`. That PC runs
`./maddis b` with your address. Messages are **not encrypted**, so don't send anything private.

---

## The island

Point at the pill to see your newest files from Downloads, Screenshots and your home folder.

| Do this | What happens |
|---|---|
| Click a file | select it (`Ctrl` or `Shift` for more, `Ctrl+A` for the page) |
| Double-click | open it |
| Rest on a file | preview a picture, a video frame or a `.txt` |
| Mouse wheel, or `<` `>` | older or newer files |
| Right-click | menu: Open, Copy, Cut, Paste, Delete, Select all, Quit |
| Hold a file and drag | the island closes, and you carry the file like in any Windows folder. Let go to **copy** it there |
| Drop files on a section | copy them into that folder |
| Camera button | save a screenshot |
| `Del` | move to the Recycle Bin |
| `F3` | show speed numbers |
| `Esc` | close the menu, then clear the selection, then close the island |

- Top right of the open island: CPU and memory of the **island**, then of your **whole PC**.
  Both CPU numbers are out of 100% of the PC, like Task Manager.
- Green dot: connected to maddis-os. Grey dot: waiting for it.
- To use your own picture, put `dot.png` next to `island.exe` in `C:\maddis`.
- It dims when you move away, and stops drawing when nothing changes.
- It never overwrites a file, and sends nothing over the internet.

---

## What it can't do yet

- Run your own C programs inside it.
- Hold much: 16 files, 1 KB each, 7 folders.
- Protect itself: a crash in the app closes maddis-os too.
- Survive a power cut in the middle of a save.

---

## Linux and Mac

Linux: `make`, then `./maddis`. The island is Windows only.

Mac (not tested):

```
cc -O2 -fno-builtin -Iarch/host kernel.c arch/host/host.c -o maddis && ./maddis
```
