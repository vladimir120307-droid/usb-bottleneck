# usb-bottleneck

A fast drive in the wrong socket, or on a cable that lacks the USB 3 wires, works fine. It's just 10 to 20 times slower, and Windows doesn't say a word. This little program does: it shows which USB devices are held back, by what, and what to do about it.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/window-dark.png">
  <img src="docs/window-light.png" width="620" alt="Pipes from the computer to every device. The pipe to a portable SSD is narrow in the middle, where it says cable.">
</picture>

*A made-up computer, this is what `usb-bottleneck --demo` shows.*

**[Download the latest release](https://github.com/vladimir120307-droid/usb-bottleneck/releases/latest)**, unpack it and start `usb-bottleneck.exe`. It's a single file of about 300 KB for Windows 10 and 11. There's nothing to install and it doesn't need an administrator. Windows asks once whether you trust it, because the exe isn't code-signed.

## What it does

- Finds out what is in the way: the socket, the cable, or a slow hub in between.
- Tells you how many USB 3 sockets are still free, and what the slow connection costs you when you copy 100 GB.
- Stays in the background if you flip the switch, and tells you when something is plugged in too slowly. When another socket or cable has helped, it says that too.
- Right click for the rest: look again, copy everything as text, no more messages about one device.

For the terminal there's `usb-list`:

```
> usb-list
Intel(R) USB 3.20 eXtensible Host Controller
  Portable SSD (E:)                           480 Mbit/s of 10 Gbit/s
  Keyboard                                    12 Mbit/s

Portable SSD (E:) could be 21 times faster
  This socket is USB 2.
  Move it to a USB 3 socket, they are often blue or marked SS. 3 are free.
  100 GB take 42 minutes over this connection and 2 minutes at full speed.
```

`--json` prints the same for other programs, and the exit code is 1 if anything is held back.

## How it knows

- **How fast it could be.** Every USB 3 device carries a list of its abilities, the BOS descriptor, and sends it even when only the USB 2 wires are connected. The program compares that with the speed of the connection.
- **Cable or socket.** A USB 3 socket is two ports in one plug, one for the USB 2 wires and one for the fast ones. Windows knows which two belong together. If a fast device shows up on the USB 2 side of such a pair, the socket is fine and the fast wires didn't connect. If the port has no fast twin, it's the socket.
- **Hubs.** A USB 3 hub is two hubs in one housing, and a naive check calls one of them slow. They are matched by the id that both carry. Hubs that are soldered onto the mainboard count as sockets of the computer.

## What it can't do

- It compares what the two sides have agreed on. It doesn't copy anything, so a drive that is slow by itself goes unnoticed. For that there's CrystalDiskMark.
- On some computers Windows doesn't know which ports share a plug. Then it says so and suggests trying the socket first, then the cable.
- Thunderbolt and USB4 docks, and charging, are a different story.
- I tested it on one desktop with five hubs, where everything runs at full speed. The slow cases are covered by tests that put a fast drive into each kind of socket of that desktop. If it's wrong on your computer, please open an issue with the output of `usb-list --raw`. It contains no serial numbers, and it can go straight into the tests.

## Development

You need Visual Studio 2022 with the C++ workload.

```powershell
git clone https://github.com/vladimir120307-droid/usb-bottleneck
cd usb-bottleneck
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
```

`usb-bottleneck --demo` opens the made-up computer. Press F5 to pull the slow drive out, and again to put it into a better socket.

| Path | What's there |
| --- | --- |
| `src/bus.cpp` | asks Windows about every port |
| `src/facts.cpp` | the answers as text, for `--raw` and the tests |
| `src/understand.cpp` | puts the two ports of a plug and the two halves of a hub together |
| `src/judge.cpp` | who is held back, by what, and what to do |
| `src/picture.cpp` | draws the pipes with Direct2D |
| `src/app.cpp` | window, icon, notifications |
| `tests/desktop.txt` | the ports of a real desktop |

MIT licence.
