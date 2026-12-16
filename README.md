# Hazmap

A Rust+ minimap overlay for Windows, written in C++ (Direct2D, DirectWrite, WinHTTP). https://sebotan.github.io/hazmap/

Designed and coded by me with some assistance of AI.

The UI was designed in Figma:

![Hazmap screens in Figma](docs/figma.png)

![Hazmap in game](docs/in-game.png)

Not the best example (I got raided) but its nice to see where home used to be (version 1.0)

## Install

Download `HazmapInstaller.exe` from [Releases](https://github.com/Sebotan/hazmap/releases/latest) and run it.
Windows may say "Windows protected your PC" since the app isn't from a known publisher.
Click "More info", then "Run anyway".

- `HazmapInstaller.exe` sets Hazmap up. It can install an always-on-top copy: it makes a code-signing
  certificate that exists only on that PC, signs Hazmap with it, deletes the private key, and places
  the signed copy in Program Files so Windows lets it sit above full-screen games.
- `Hazmap.exe` is the overlay itself: the map, your team, the server clock, the player count and queue, and Settings.
- Right-click the map to open Settings, or use the tray icon.
- Options in Settings: turn the clock and player count on or off, and "With Rust" which starts Hazmap
  with Windows and only shows the map while Rust is open. "Focus" hides the map when you tab out of Rust.
- Running a newer installer updates an installed Hazmap and keeps the sign-in and settings.
- Logging out removes the sign-in, settings, the installed copy and the certificate.

## Build

Needs Visual Studio with the C++ desktop tools. From PowerShell:

```powershell
.\build.ps1
```

Output goes to `out\`: `Hazmap.exe`, `HazmapInstaller.exe` (with Hazmap packed inside) and
`hazmap-native-dev.exe` (run with `--dev` to use a separate test profile).

Fonts and icons from other projects are credited in `THIRD-PARTY-NOTICES.txt`.

Hazmap is fan-made and not made by or connected to Facepunch Studios or Valve.

Copyright (c) 2026 Seabass. Licensed under [GPL-3.0](LICENSE).
