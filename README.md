<h1 align="center">onyxshell</h1>

<p align="center">A clean, dark home screen for the Nintendo Switch.</p>

onyxshell replaces the Switch HOME menu with something quieter: true black for OLED panels, thin lines, one accent color and springy motion. Your games, a control panel and the settings you actually use, nothing else.

## Highlights

- **Your library, front and center.** The game you're playing comes first, then the ones you played last. Use L and R to move between Home, All games, Homebrew and your collections. Press − in the library to create or edit a collection. Press + on a game or homebrew app to add it. Removing a collection leaves its contents installed. The library refreshes when you install a game or change game cards. Press X on the running game or app to close it.
- **Control panel over anything.** Hold HOME, press `−` or swipe in from the right edge. It slides in from the right over the menu and over a running game, which keeps running: Wi-Fi, Bluetooth, airplane mode, controllers, volume, brightness with auto-brightness, temperature and free space. Hold the power button for sleep, restart and power off.
- **Replaces the system overlay.** Volume and brightness indicators, short notifications (screenshot saved, charging, low battery) and the game launch screen are drawn by onyxshell too, in the same style.
- **Settings in one place.** Pair Bluetooth headphones, check game sizes on internal storage and microSD, set the clock and adjust TV output. Settings also keeps the last 32 notifications on the SD card. You can clear them under Notifications.
- **Backgrounds.** Black, animated waves, stars or fog, or your own pictures and animated WebP.
- **Touch and buttons.** Everything works with both, including the hints at the bottom of the screen.
- **English and Ukrainian.**
- **System sounds.** UI sounds come from your console's firmware, so nothing copyrighted ships with the app.

## How it fits together

onyxshell replaces the system HOME menu and the system overlay. It is four small pieces:

| Piece | Where it goes on the SD card | What it does |
| --- | --- | --- |
| `onyxcore` | `atmosphere/contents/0100000000001000/exefs.nsp` | Runs in place of the HOME menu. Draws nothing: handles the HOME and power buttons, sleep, games and the Album, and starts the interface. |
| `onyxshell.nro` | `config/onyxshell/onyxshell.nro` | The interface you see. |
| `onyxloader` | `atmosphere/contents/0100000000001009/exefs.nsp` | Starts the interface and homebrew (hbmenu) in the Mii editor's slot. The Mii editor itself is unavailable while it's installed. |
| `onyxoverlay` | `atmosphere/contents/010000000000100C/exefs.nsp` | Runs in place of the system overlay: the control panel, power window, volume and brightness indicators, notifications and the game launch screen, drawn over whatever is on screen. |

On first start, the shell automatically installs **Onyx Box** (`05A79C42B6E82000`) to microSD for running homebrew with application memory. It uses an embedded template and the console’s system services. Launching the unsigned application requires compatible signature patches. No key file is needed. The running homebrew app appears first on Home and has a green dot in Homebrew. Press A to resume or X to close. Its Home tile disappears on exit unless pinned. Onyx Box itself only appears in the stock menu. The Kefir Hub dock button uses its own installed title.

When migrating, onyxshell backs up a recognized legacy Kefir override in `config/onyxshell` after Onyx Box maps its first NRO. Unrecognized files are left alone. The standalone forwarder has not yet been tested on hardware.

Use emuMMC and keep a way back. Removing the three overrides above restores the stock menu. Remove Onyx Box separately in the stock Data Management menu after disabling onyxshell. If the interface fails to start twice in a row, onyxcore switches back to the stock menu by itself; onyxoverlay does the same for the system overlay.

Custom backgrounds go in `sd:/config/onyxshell/backgrounds`: PNG or JPG pictures, or WebP (animated works too). To turn a video or GIF into an animated WebP on your PC:

```sh
ffmpeg -i input.mp4 -vf "fps=30,scale=1280:-2" -loop 0 -c:v libwebp_anim -quality 80 background.webp
```

## Onyx Bridge

Use a Windows PC to inspect the running shell, take screenshots, test navigation, manage SD files, check RAM usage and send a new UI build over the local network. The bridge is off by default. See the [MCP setup and tool reference](docs/mcp.md) for pairing, permissions and recovery.

## Build

Install Python 3 and [devkitPro](https://devkitpro.org/wiki/Getting_Started) with the Switch toolchain, then:

```sh
pacman -S switch-dev switch-sdl2 switch-sdl2_image switch-libwebp switch-mesa switch-glad switch-libdrm_nouveau
make                      # onyxshell.nro
make -C core              # onyxcore.nsp
make -C loader            # onyxloader.nsp
make -C overlay           # onyxoverlay.nsp
make -C switcher          # recovery NRO, built after the four components above
```

Copy the four files to the places in the table above. Put `switcher/onyxshell.nro` in `sd:/switch/onyxshell/` for recovery from hbmenu. `tools/home.py install` builds everything and copies it over FTP.

## License

[GPLv3](LICENSE).

Uses [NanoVG](https://github.com/memononen/nanovg) (zlib), [stb](https://github.com/nothings/stb) (public domain / MIT) and the Onest font (SIL Open Font License). libnx, SDL2, libwebp and Mesa are provided by devkitPro under their own licenses.
