# How to run maddis

You need Windows with Ubuntu (WSL). Type everything in **Ubuntu**.

## 1. Install (one time)

```
sudo apt install -y git build-essential gcc-mingw-w64-x86-64
git clone https://github.com/maddi115/tinyos ~/tinyos
cd ~/tinyos
make windows
make directory
. ~/.bashrc
```

## 2. Start

```
maddis island
```

The island (the pill) shows up at the top of your screen.
Your terminal goes to `~/maddis` and your prompt turns **neon blue**. Blue means you are in maddis.

## 3. Use it

| Type this | What it does |
|---|---|
| `maddis` | show your directory |
| `maddis new my-app` | make an app |
| `maddis run my-app` | run it (Ctrl+C stops it) |
| `maddis notify hello` | pop up a message on the island |
| `maddis help` | show all commands |

## 4. Where things go

| Folder | What goes in it |
|---|---|
| `~/maddis/apps` | your apps |
| `~/maddis/guests` | other people's apps (always sandboxed) |
| `~/maddis/files` | your files |

**Before you run someone else's app**, type `maddis check`. It should end with "the sandbox holds".

## 5. Stop

- The island: right-click it, then **Quit**.
- The blue: type `cd ~`.

## After you change the code

Quit the island first, then:

```
cd ~/tinyos
make windows
make directory
```

## If something goes wrong

| You see | Do this |
|---|---|
| `maddis: command not found` | type `. ~/.bashrc` or open a new terminal |
| `Permission denied` when you type `make windows` | the island is still open. Quit it and try again |
| `there is no maddis directory` | type `cd ~/tinyos && make directory` |

More about how it works: [README.md](README.md)
