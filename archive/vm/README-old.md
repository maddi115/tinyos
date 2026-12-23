# maddis-os

A tiny operating system built from scratch.
No Linux code inside. No C library. Every line was written for this OS.

It was inspired by Jonathan Blow's idea that operating systems got too complicated,
and that a simpler OS, built for today's many-core computers, would be better.

It also follows a rule from Terry Davis (TempleOS): **one person should be able to read and
understand the whole OS.** maddis-os is about 660 lines (C + a little assembly) and about 22 KB.

---

## Is it Linux?

**No.** Here is how the layers stack up when you run it:

```
Windows                      (your real PC)
  └── WSL / Ubuntu           (Linux, running inside Windows)
        └── QEMU             (a program that PRETENDS to be a whole computer)
              └── maddis-os  (our OS, running on that pretend computer)
```

- Linux only runs **QEMU**, the pretend computer.
- maddis-os runs **on** the pretend computer. It never calls Linux.
- It's like a game console emulator on a laptop: the game isn't made of the laptop.

How we know there's no Linux inside:

- It's built with `-nostdlib -ffreestanding`. That means: **use no outside code at all.**
- Even simple things like `print` and "compare two words" are written by hand in `kernel.c`.
- It talks straight to the (pretend) hardware: the screen chip, the clock, the power button.

---

## Is it faster than Linux?

**Not yet, and that's not what it tests.**

- QEMU *pretends* to be a RISC-V chip. Pretending is much slower than real hardware.
- The `speedtest` command compares **two ways of talking to the OS, inside maddis-os**:
  - **Old way (trap):** the app stops, jumps into the OS, then comes back. Linux, Windows and Mac work like this.
  - **New way (mailbox):** the app drops numbers in shared memory and keeps going. The OS on another core picks them up.
- The mailbox usually wins by about 2x to 6x. The exact number changes each run.

---

## The big idea in one picture

```
   CORE 0: the OS                      CORE 1: the app
   ---------------                     ----------------
   never sleeps                        does its work
   checks the keyboard  <-- MAILBOX <--  drops messages here
   checks the mailbox      (shared       never traps into the OS
                            memory)
```

- Most OSes make the app **stop and wait** every time it needs the OS.
- maddis-os gives the OS **its own core**. The app just leaves notes in a mailbox.
- Nobody stops. Nobody waits.

---

## What happens when it boots (step by step)

1. QEMU turns on the pretend computer with **2 cores**.
2. Both cores start at the same spot: `_start` in `start.S`.
3. Each core asks "which core am I?" and gets its own stack (scratch memory).
4. **Core 0** jumps to `kmain()`. That's the OS.
5. **Core 1** jumps to `app_main()`. That's the app.
6. The OS clears the screen, prints the neon blue logo, and shows the `maddis-os>` prompt.
7. The OS loops forever. Each time around it checks:
   - Is there a message in the mailbox? Print it.
   - Did you press a key? Handle it.
8. The app loops forever, waiting for a job from the OS.

---

## The files

| File | What it does |
|---|---|
| `kernel.c` | The whole OS: disk driver, network, mailboxes, file system, commands, speed test. **The same on every chip.** |
| `arch/riscv/` | The RISC-V parts: `start.S` (first code), `arch.h` (screen, clock, walls), `kernel.ld` (memory layout). |
| `arch/x86/` | The x86_64 parts: same three files. Also switches the chip into 64-bit mode and wakes up core 1. |
| `arch/host/` | Hosted mode: maddis-os as a normal program. `host.c` is everything it borrows from Windows, Linux or Mac. |
| `island/island.c` | The pill at the top of your Windows screen. |
| `windows/` | One-click launchers for Windows. |
| `Makefile` | The build recipe. `make run` starts RISC-V, `make run-x86` starts x86. |

Only the `arch/` folder changes per chip. To add a new chip, add a new folder.

---

## The file system

Simple on purpose. A file is **a name + its bytes**. That's it.

| Today (Linux / Windows) | maddis-os |
|---|---|
| About 8 layers between an app and the disk | About 2 |
| 3+ traps to read a file (`open`, `read`, `close`) | No traps |
| Each file has an owner, a group, permissions, 3 timestamps, links... | Name + bytes |
| Supports dozens of file system types | One |

**How it's saved:** the whole file system is one block of raw bytes in memory.
Every time something changes, maddis-os copies that block straight to the disk (`disk.img`).
When it boots, it copies the block back. No converting, no layers.

Limits: 16 files, 1024 bytes each, 7 folders (one level deep).

### Files through the mailbox

The app on core 1 never touches files itself. It drops a request in a **file mailbox**
("save app.txt", "read app.txt"), and the OS on core 0 does the job and puts the answer back.

```
App (core 1):  "save app.txt = ..."  --> FILE MAILBOX -->  OS (core 0) saves it
App (core 1):  "read app.txt"        --> FILE MAILBOX -->  OS (core 0) sends it back
```

Type `appfiles` to watch it happen. 2 file jobs, 0 traps.

---

## Commands

| Type this | What it does |
|---|---|
| `help` | show all commands |
| `clear` | clean the screen |
| `echo hi` | print what you type |
| `bytes hi` | see letters as bytes (8 on/off switches) |
| `ls` | list files, folders and how many bytes they use |
| `write a.txt hi` | make a file called `a.txt` with `hi` inside |
| `write a.txt` | then paste or type many lines, end with a line that is just `.` |
| `cat a.txt` | show what's in a file |
| `rm a.txt` | delete a file |
| `mkdir notes` | make a folder |
| `cd notes` | go into a folder (`cd ..` or `cd /` to go back) |
| `pwd` | show which folder you're in |
| `size` | how many bytes maddis-os and your files use |
| `appfiles` | the app on core 1 saves and reads a file through the mailbox |
| `badapp` | a bad app tries to read your files directly. The chip's walls stop it |
| `send hi` | send a message to the other maddis-os window |
| `sendfile a.txt` | send a file to the other maddis-os window |
| `net` | network status |
| `whoami` | who you are |
| `uname` | what OS this is |
| `cores` | show what each core is doing |
| `run 20` | core 1 sends 20 messages through the mailbox |
| `speedtest` | old trap way vs. new mailbox way |
| `exit` or **Ctrl+C twice** | turn off maddis-os (files stay on the disk) |

---

## The walls (safety)

The app on core 1 runs in **user mode**, locked in a room by the chip itself (RISC-V **PMP**):

| Memory | The app can... |
|---|---|
| OS code | read and run it, but not change it |
| Its own room (mailboxes, its stack) | read and write |
| Everything else (your files, the disk, the screen) | **nothing. The chip blocks it** |

If the app breaks a rule, the chip stops it, the OS prints a `[WALL]` message, and the app is restarted.
Your files stay safe. Type `badapp` to see it. The walls cost well under 1 KB, because the chip does the checking.

---

## Two maddis-os talking to each other

Two windows, connected by a pretend network cable. No internet layers (no IP, no TCP):
just raw packets in our own tiny format that starts with `MDOS`.

1. In one Ubuntu window: `make a`  (start this one first)
2. In a second Ubuntu window: `make b`
3. In either one: `send hello`, or `sendfile poem.txt`

Window B keeps its own disk, called `disk-b.img`.

---

## How to run it (Ubuntu / WSL)

Install the tools once:

```
sudo apt install -y gcc-riscv64-unknown-elf qemu-system-misc
```

Build and start (the first time, this also makes an empty 1 MB disk called `disk.img`):

```
make run
```

Erase all your files: `make wipe`

---

## x86_64 version (your PC's own chip)

Same OS, same commands, same `disk.img`. Install once:

```
sudo apt install -y qemu-system-x86
```

Start it:

```
make run-x86
```

It prints `speed: -accel kvm` if your real CPU runs maddis-os directly (full speed),
or `speed: -accel tcg` if it's emulated (still works, just slower).

| | RISC-V | x86_64 |
|---|---|---|
| Wakes up in | 64-bit mode, both cores at once | old 32-bit mode, only core 0 |
| Walls | PMP (byte ranges) | page tables + rings (4 KB pages) |
| Old-way trap | `ecall` | `int 0x80` |
| Screen + keyboard | UART chip at a memory address | serial port (COM1) |
| Disk + network | virtio | **same virtio code** |

Two x86 windows: `make a-x86` in one, `make b-x86` in another.

Leave with **Ctrl+C twice**.

---

## What it can't do (yet)

- Small disk: 16 files of 1 KB each.
- No internet. The network only talks to another maddis-os.
- No graphics, windows or mouse. Just text.
- Only runs on a pretend RISC-V computer (QEMU), not on your real PC's chip.

## Ideas for next steps

- **Bigger disk:** more and bigger files.
- **AMD version:** boot from a USB stick on a real PC.
- **More apps on more cores**, each with its own mailbox.

---

## The island (a pill at the top of your Windows screen)

`island/island.c` is a small Windows program. It floats at the top of your screen
and shows messages from maddis-os. The dot is green when it's connected, grey when it's waiting.

```
maddis-os  --COM2 (second serial port)-->  localhost:4444  -->  island.exe
```

Install the Windows compiler once (in Ubuntu):

```
sudo apt install -y gcc-mingw-w64-x86-64
```

Build everything and copy it to `C:\maddis`:

```
make windows
```

Then in PowerShell:

```
C:\maddis\start-maddis.bat
```

In maddis-os, type `notify hello there` and watch the pill.
Messages from the other maddis-os window (`send hi`) pop up there too.

### Your files on hover (island v2.4)

Point at the pill and it opens a panel with your newest Windows files:

| Section | Folder |
|---|---|
| Downloads | your Downloads folder |
| Screenshots | your Pictures\Screenshots folder |
| Home | your home folder (C:\Users\you) |

- Each section shows the 13 most recent files, newest first, with size and age.
- **The list never scrolls - it flips pages.** The mouse wheel (no click needed), the `<` `>` arrows in a
  section's header, and `PageDown` / `PageUp` / `Left` / `Right` all move one whole page of that section.
- **Click selects, double-click opens**, like a file explorer. `Ctrl`+click adds or removes one,
  `Shift`+click takes a range, `Ctrl+A` takes the page.
- **Right-click opens a menu with the same actions on the mouse**: Open, Copy, Cut, Paste, Delete,
  Select all - and **Quit**, so you never need Task Manager.
- `Ctrl+C` copies the selection to the clipboard in Explorer's own format. If a picture is selected, the
  picture itself goes on the clipboard too. `Ctrl+X` cuts; `Ctrl+V` pastes into the section under the
  mouse (files only, never overwriting) - and if the clipboard holds a picture, it is saved as `pasted.png`.
- `Del` moves the selection to the Recycle Bin. There is no permanent delete.
- **The camera button** beside your picture in the pill takes a screenshot of the whole screen (the
  island hides itself for that frame) and saves it in your Screenshots folder as `Screenshot (N).png`,
  the first free N, never overwriting.
- Drag files from Explorer onto a section to copy them into that folder. Nothing is ever overwritten.
- **Rest on a file** and a 300 x 300 card appears to the right of the pointer: pictures, a still frame of
  a video, or the start of a `.txt` file. The card shows the file's name and "loading…" at once, and the
  picture lands in it when it is ready. The picture is read on a background thread, so a 19 MB
  screenshot no longer freezes the animation - and each file is read **once**, not once per frame.
- **Hovering out closes the panel smoothly** - it eases shut, and the card fades with it. It closes even
  when something is selected; the selection is kept.
- **Press a file row and move: the file lifts off and follows the cursor** (v2.4). It is a real
  Windows drag, so you can drop it on the Desktop, into a folder in Explorer, into a chat app. It
  carries **exactly the one file under the pointer** - never the selection - and it can only **copy**:
  a drop can never move or delete anything.
- **The island stays, and it goes quiet when you leave it** (v2.5): it dims to about a third
  after 3 seconds with the pointer away, and lights up again when you come back. It never vanishes -
  a program that disappears looks like a program that crashed. The file **panel** still closes when
  you move away, exactly as before.
- **It sleeps when nothing happens** (v3.0): the island used to redraw sixty frames a second
  for ever - a whole CPU core and a constant stream of pixels into the screen. It now runs on the
  real clock, uploads only the part that changed, and goes to sleep when it is still. Press **F3**
  to see its own fps, draw time and upload size.
- `Esc` closes the menu first, then clears the selection, then closes the island.
- The look is a black theme in the shadcn style; the text is **Inter**, shipped in `island/fonts/`.

**The source is split into ten files**: `island.c` (the app), `panel.c` (the file list), `actions.c` (what
you can do to a file), `preview.c` (the preview card), `pvstate.c` (the rules for handing a preview from
the background thread to the UI - plain C, no Windows, so it can be tested on its own), `gesture.c`
(the rules for the drag and for the island's own brightness - plain C as well), `oledrag.c` (dragging
a file out), `menu.c` (the right-click menu) and `draw.c` (every pixel), with `island.h` holding what
they share. `make island` builds them into one `island.exe`.

**What gets read from your disk.** To draw the list it reads only names, sizes and dates. A preview
reads the file you are pointing at (a picture, a video frame, or the first 4 KB of a text file), and
a file's bytes are read when you click it. Nothing is sent anywhere. Pictures are decoded by Windows'
own picture engine; video frames come from the same shell thumbnail maker Explorer uses.

---

## Hosted mode: maddis-os as a normal program

Same `kernel.c`, same commands, same `disk.img`. No QEMU, starts instantly, runs on your real cores.

| | Real OS (`make run-x86`, `start-maddis-vm.bat`) | Hosted (`maddis`, `maddis.exe`) |
|---|---|---|
| Runs on | QEMU (WHPX / KVM) | Windows, Linux, Mac, any terminal |
| Core 0 / core 1 | real cores, owned by maddis-os | 2 threads on real cores |
| Walls | on (the chip enforces them) | off |
| Network | raw packets, this PC only | UDP: can reach another PC |
| Idle | spins (it owns the core) | naps when quiet (laptops, phones) |
| Speedtest compares the mailbox to | a trap into maddis-os | a trip into Windows / Linux / Mac |

The rules it follows:

- **Jonathan Blow:** no layers, no libraries. Hosted mode only borrows what every OS already has:
  a terminal, threads, a clock, one file, a socket. On Windows that's 4 built-in system files, nothing to install.
- **Terry Davis:** one person can read it all. Everything borrowed lives in one file, `arch/host/host.c`.
- **Hans Reiser's file system idea:** small files should be cheap. A file is still just a name + its bytes,
  saved as one raw block.

### Build and run

Ubuntu / Linux:

```
make host
./maddis
```

Windows (build from Ubuntu, then run in PowerShell):

```
make windows
C:\maddis\start-maddis.bat
```

Mac (Terminal, with Xcode's command line tools):

```
cc -O2 -fno-builtin -Iarch/host kernel.c arch/host/host.c -o maddis
./maddis
```

### Chat between two windows

```
./maddis a          (window A, start first)
./maddis b          (window B, keeps its own disk-b.img)
```

Then `send hello` in either one. To chat with another PC, give its address: `./maddis a 192.168.1.20`
(window B on that PC runs `./maddis b <your address>`). Over the real internet, the routers in between
must let UDP ports 4321 and 4322 through.

