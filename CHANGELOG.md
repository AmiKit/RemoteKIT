# Changelog

## 1.1

- Added a version for Raspberry Pi. It needs the 64-bit Raspberry Pi OS,
  Bookworm or newer.
- Sped up the mouse and keyboard while the whole Amiga screen keeps
  changing. On a slow Wi-Fi, a click could take 2 to 3 seconds to show its
  effect. Now it is usually well under a second.
- You can now choose the one computer that may connect. Start RemoteKIT with
  its address, for example RemoteKIT FROM 192.168.0.10 LOOP, and add the
  Amiga in the Internet tab.
- The start window now stays open until the Amiga answers. Until now, you
  saw nothing for up to 5 seconds if the Amiga was off.
- Fixed a picture that froze on Windows. It happened while you held the
  window by its title bar, and after you locked and unlocked Windows. The
  connection could end, too.
- Fixed a missing picture when RemoteKIT started before the driver of the
  graphics card. Only starting RemoteKIT again helped.
- Fixed the window on a second monitor with different scaling. You saw only
  a part of the picture, and on a Mac the start window could be blank.
- Fixed a window that took up to 30 seconds to close on Windows when the
  Amiga had stopped answering.
- Fixed a connection that could end when you did nothing for 30 seconds.
- Fixed three problems on Linux. The window could reach below the screen,
  accented letters could get lost in Ubuntu 24.04, and text was unreadable
  with some system fonts.
- Fixed RemoteKIT not quitting under Amiberry when you had started it with
  LOOP.

## 1.0

- First release.
