# maddis

Your own small directory of files and C apps, inside your normal terminal.
It comes with **the island**: a pill at the top of your Windows screen.

---

## Start it

From Ubuntu, type:

```
maddis
```

You see the logo and your directory. You are still in your normal terminal.

**Neon blue means you are in maddis.** Type `cd ~/maddis` and your prompt turns blue. Leave, and it goes
back to normal.

To start the island, type `maddis island`. Or double-click `C:\maddis\start-maddis.bat` in Windows:
that opens both.

---

## Your directory

```
~/maddis/
|
|-- core/       THE FOUNDATION      runs apps and checks what they ask for
|-- apps/       YOUR APPS           trusted
|-- guests/     OTHER PEOPLE'S APPS always sandboxed
|-- allowed/    what you said guests may do
|-- files/      YOUR FILES          plain files: use cd, ls, any editor
|-- build/      finished programs
`-- live        cpu, ram and running apps, made when you ask (maddis live)
```

**The folder decides how much an app is trusted.** Nothing else does.

---

## Commands

| Type this | What it does |
|---|---|
| `maddis` | show your directory |
| `maddis new hello` | make a new app |
| `maddis run hello` | build it and run it (Ctrl+C stops it) |
| `maddis stop hello` | stop it from another terminal |
| `maddis notify build done` | pop up a message on the island |
| `maddis live` | CPU, memory and running apps |
| `maddis island` | start the island and go to your directory |
| `maddis check` | attack the sandbox and see if it holds |

---

## Write an app

`maddis new hello` makes `apps/hello/main.c`:

```c
#include "maddis.h"

void app(void) {
    maddis_print("hello from hello");
}
```

Everything an app can do is in one short file, `core/maddis.h`: print, save and read its own files,
pop up on the island, see CPU and memory, and rest.

Apps in `apps/` can also use all of normal C, like `printf` and `fopen`.

### Share an app

Send its folder. The other person puts it in their `guests/` folder and types `maddis run`.

An app that will be a guest can only use what is in `maddis.h`. If it wants to pop up on the island
or see CPU and memory, add a file called `wants.txt` with `notify` or `live` in it, one per line.
The person running it is asked once.

---

## The sandbox

| | Your apps | Guests |
|---|---|---|
| Its own `files/` folder | yes | yes, 1 MB at most |
| Pop up on the island | yes | only if you say yes, with its name in front |
| Your files | yes | **no** |
| Internet | yes | **no** |
| Start other programs | yes | **no** |
| Memory | no limit | 64 MB |
| A whole CPU core for 10 seconds | yes | it gets stopped |

How it works:

```
guest --> mailbox --> core checks it --> yes or no
  |
  X  Linux refuses everything else
```

1. **While it is built**, gcc runs in a small closed room. It can see the compiler and the app, not your files.
2. **Before its first line runs**, Linux is told to refuse everything except: open the mailbox, wait, and exit.
   Break that rule and the app is ended on the spot. It can't be switched off again.
3. If a lock can't be put on, the guest does not run.

**Its limits.** No sandbox is perfect. A bug in Linux itself could still let something out, so be careful
with code from strangers. To trust a guest fully, move its folder to `apps/`. Read its code first.

It works in Ubuntu (also inside Windows) on normal PC chips. It does not run on Windows alone or on a Mac.

---

## Where the ideas come from

Inspired by these people and projects. None of them made or approved this.

| From | The idea | Here |
|---|---|---|
| Jonathan Blow | few layers, plain files, no package manager | an app is one folder and one `.c` file |
| Jonathan Blow | leave notes instead of stopping to call the OS | the mailbox. For a guest it is the only way out |
| Hans Reiser | small things can each be their own small file | `allowed/` has one tiny file per guest |
| Plan 9 | ask for live numbers by name | `maddis live cpu` |
| Terry Davis | one person can read all of it | `core/` is about 1,100 lines |

Not built yet: packing everything into one `.pak` file, and a web version.

---

## The project

```
tinyos/
|-- foundation/       the maddis directory: core/, starter apps, install.sh
|   `-- core/         read in this order: maddis.h, mailbox.h, run.c, box.c
|-- island/           the pill (its own guide: island/ARCHITECTURE.md)
|-- windows/          start-maddis.bat
|-- kernel.c          the old maddis-os prompt
|-- arch/host/        what kernel.c borrows from Windows and Linux
|-- contextforagents.md   rules for AI helpers
`-- archive/vm/       the old VM experiment, not used
```

Change the foundation in `foundation/core`, not in `~/maddis/core`: installing replaces that one.

After you change something:

```
cd ~/tinyos && make check          the directory and the sandbox
cd ~/tinyos && make windows        the island (quit it first)
```

First time only: `sudo apt install -y build-essential gcc-mingw-w64-x86-64`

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

- Top right: CPU and memory of the **island**, then of your **whole PC**, like Task Manager.
- To use your own picture, put `dot.png` next to `island.exe` in `C:\maddis`.
- The dot is green only while the old maddis-os prompt is open. Messages work either way.
- It never overwrites a file, and sends nothing over the internet.

---

## The old maddis-os prompt

The first version was its own prompt with its own files. It still works: `C:\maddis\start-maddis-os.bat`,
or `make && ./maddis` in Ubuntu. Type `how` in it to see how its mailbox works.
Its files were copied into `files/from-maddis-os` when you installed.
