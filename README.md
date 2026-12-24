<h1><img src="images/icon128.png" width="128" height="88" alt=""><br>RemoteKIT<br><sub>See and control your Amiga from Windows, macOS or Linux over the network.</sub></h1>

RemoteKIT was inspired by amigent by Andreas Wendorf (Akustikrausch), which does much more:
https://github.com/akustikrausch/amigent

RemoteKIT, on the other hand, does one job, and does it best: full colour, full speed, full control, no AI features.

I made it because the flat cable on my PiStorm broke, and my Amiga lost its HDMI output. I needed another
way to reach it. This is the result. You may find it useful too, for example when:

- you have one monitor and don't want to switch its input between PC and the Amiga,
- your monitor does not take the Amiga's 15 kHz picture (RemoteKIT shows native screens too),
- your Amiga sits in another room, or has no monitor at all,
- you want screenshots or a video of Amiga programs, taken on your computer.

So I'm sharing it.

<p align="center"><img src="images/connect.png" alt="Start window with an Amiga found on the local network"></p>

![RemoteKIT window showing an Amiga Workbench in 1920x1080](images/remotekit.png)

## Download

**[RemoteKIT.zip](https://github.com/AmiKit/RemoteKIT/releases/latest)**

Unpack it (on the Amiga with UnZip). It holds a folder for each system.

> [!WARNING]
> **RemoteKIT HAS NO PASSWORD AND NO ENCRYPTION!** Anyone who can reach its port can see and control the Amiga.
> Use it only on your home network and never open the port to the internet; from outside, go through a VPN.
> To let only one computer connect, see [Allow only your computer](#allow-only-your-computer)

## Features

- **FAST!** Sends only the parts of the Amiga screen that changed, compressed.
- **FULL COLOUR!** Shows RTG screens up to 32 bits and native screens with their palette.
- **SHARP!** Zooms 1X, 2X, 3X or MAX (the largest that fits) and never scales down.
  Goes full screen with one key.
- **FINDS YOUR AMIGA** on the local network by itself.
- **FOLLOWS THE FRONT SCREEN.** Bring another screen to the front on the Amiga and the window shows it.
- **MOUSE FULLY SUPPORTED.** Your computer's mouse moves the Amiga pointer like a real mouse, not by jumping,
  so it works even with programs that need real mouse movement, like MagicMenu, AmiStart and Directory Opus 5.
  The wheel scrolls (NewMouse).
- **KEYBOARD FULLY SUPPORTED.** Your computer's keyboard types on the Amiga. Windows or Cmd keys work as Amiga
  keys.
- **SMALL BINARY.** Takes 40 KB on the Amiga and one file on your computer, no installation.

## What you need

- Amiga: 68020 or better, AmigaOS 3.x, a TCP/IP stack with bsdsocket.library 4 (for example Roadshow).
  RTG screens need cybergraphics.library 41 (Picasso96 or CyberGraphX).
- Windows 10 or 11.
- macOS 10.13 or newer, Apple silicon or Intel.
- Linux on x86-64 with glibc 2.34 or newer (Ubuntu 22.04, Debian 12, Fedora 35 or later) and the SDL2,
  FreeType and fontconfig libraries. On Debian and Ubuntu: `sudo apt install libsdl2-2.0-0 libfreetype6 libfontconfig1`
- Raspberry Pi with the 64-bit Raspberry Pi OS (Bookworm or newer) and the same libraries as Linux.

## On the Amiga

1. Copy `RemoteKIT` to `C:`.
2. In a Shell, type `RemoteKIT LOOP`. It prints the address and port to use on your computer.
3. To start it with every boot, add this line at the end of `S:User-Startup`:

       C:RemoteKIT >NIL: LOOP

   The TCP/IP stack must be running by then (Roadshow usually is). With a stack started later, such as Miami
   or AmiTCP from WBStartup, start RemoteKIT after it.

To stop it, type `RemoteKIT` again. For another port, stop it first, then type `RemoteKIT PORT 6911 LOOP`
(the default port is 6910). With LOOP, RemoteKIT keeps trying when the port is busy.

### Allow only your computer

To let only one computer connect, start RemoteKIT with the address of that computer, for example:

    RemoteKIT FROM 192.168.0.10 LOOP

To find the address, type `ipconfig` on Windows or `ip addr` on Linux; on a Mac, look in the Network settings.
If there are more, take the one that begins like the address of your Amiga.

Connections from any other address are closed at once. If RemoteKIT is already running, stop it first.
To start it this way with every boot, replace the RemoteKIT line in `S:User-Startup` with:

    C:RemoteKIT >NIL: FROM 192.168.0.10 LOOP

The Amiga is then not listed in the Local network tab; add its address in the Internet tab. If your computer
gets a new address, use the new one after FROM, or you will not be able to connect.

To stop it, type `RemoteKIT FROM 192.168.0.10`. `RemoteKIT` alone does not stop a copy started with FROM.

## On Windows

Start `Windows/RemoteKIT.exe`. Windows may warn you the first time, because the program is not signed: click
More info, then Run anyway. The Local network tab lists the Amigas it finds; pick one and click Connect. An Amiga
it cannot find goes in the Internet tab: type its address and port, click Add, then Connect.

You can also start it with an address, and a port if needed:

    RemoteKIT.exe 192.168.0.225
    RemoteKIT.exe 192.168.0.225:6911

## On a Mac

Move `macOS/RemoteKIT` to Applications and start it. The first time, macOS asks whether RemoteKIT may find
devices on your local network: click Allow, or the Local network tab stays empty.

## On Linux and Raspberry Pi

Start `Linux/RemoteKIT` or `RaspberryPi/RemoteKIT`, with an address and port if you like:

    ./RemoteKIT
    ./RemoteKIT 192.168.0.225:6911

## In the window

| Windows, Linux | Mac | What it does |
|:---:|:---:|:---:|
| F11 | Ctrl+Cmd+F | full screen on and off |
| F12 | F12 | hide or show the bar |
| Ctrl+F12 | Ctrl+F12 | quit |
| Scroll Lock | F13 | Help |

The bar shows Input lag (from a click or key press to the change on screen), Stream (data from the Amiga) and
Network ping. A red value comes with a hint. Click 1X, 2X, 3X or MAX in the bar to zoom; only the sizes that fit
your monitor are shown.

## Limits

- One computer at a time; a second one is refused.
- HAM screens are not shown; the mouse and keyboard still work. Dual playfield screens show wrong colours.
- The Amiga's own mouse pointer is not shown; you see your computer's pointer.
- The Amiga needs free memory for a copy of the screen it shows. After freeing memory, bring another screen to
  the front or connect again.
- Games and demos that switch AmigaOS off (WHDLoad, most demos) can stop the network as well. When the Amiga
  stays silent for 30 seconds, the connection ends; connect again when it is back.

## Build from source

- Amiga: `sh source/amiga/build.sh` with Bebbo's amiga-gcc in /opt/amiga; its tests run under vamos from amitools.
- Linux: `sh source/app/build.sh` with gcc and the SDL2, zlib, FreeType and fontconfig development packages.
- Windows: `sh source/app/win.sh` in WSL with MinGW-w64, SDL2 for MinGW and zlib for MinGW.
- macOS: `sh source/app/mac.sh` with the Xcode command line tools and SDL2.framework.

The first lines of each script list what it needs. Run `source/amiga/build.sh` first: the app tests use its output.

## Credits & Licence

RemoteKIT by Ján Zahurančík / AmiKit\
AmiKit - Modern Retro Amiga Experience, https://amikit.amiga.sk

Special thanks to Philipp Lonke for beta testing.

The Amiga program uses zlib by Jean-loup Gailly and Mark Adler (zlib licence, see [source/amiga/zlib/LICENSE](source/amiga/zlib/LICENSE)).
The apps for Windows and macOS include SDL2 (zlib licence), https://www.libsdl.org

RemoteKIT is free software under the GNU General Public License version 3, see [LICENSE](LICENSE)

## Disclaimer

THIS SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED. YOU USE IT AT YOUR OWN RISK. THE AUTHOR IS NOT LIABLE FOR ANY
DAMAGE OR LOSS OF DATA THAT ITS USE MAY CAUSE.
