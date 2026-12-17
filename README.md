<h1 align="center">onyxshell</h1>

<p align="center">A clean, dark home screen for the Nintendo Switch.</p>

onyxshell replaces the Switch HOME menu with something quieter: true black for OLED panels, thin lines, one accent color and springy motion. Your games, a control panel and the settings you actually use, nothing else.

![Onyx Shell home screen](docs/home.png)

![Library and navigation tabs](docs/library.png)

*Edited screenshots. The covers, titles and profile icon are fictional.*

## Highlights

The HOME interface renders at 1280×720 in handheld mode and 1920×1080 in TV mode. The HDMI output setting and game resolution stay unchanged.

- **Your library, front and center.** The game you're playing comes first, then the ones you played last. Use L and R to move between Home, All games, Homebrew and your collections. Press − in the library to create or edit a collection. Press + on a game or homebrew app to add it. Removing a collection leaves its contents installed. The library refreshes when you install a game or change game cards. Press X on the running game or app to close it.
- **Control panel over anything.** Hold HOME, press `−` or swipe in from the right edge. It slides in from the right over the menu and over a running game, which keeps running: Wi-Fi, Bluetooth, airplane mode, controllers, volume, brightness with auto-brightness, temperature and free space. Hold the power button for sleep, restart and power off.
- **Save backups.** Close the game, press + in the library and choose Actions → Save data. Select the profile and create a backup or choose a dated copy to restore. The shell uses the DBI ZIP layout under `sd:/dumps` used by Kefir Hub. It checks the title and account IDs and backs up existing progress before a restore. This covers existing account saves in the default folder. Device saves and custom backup locations are outside this feature.
- **Music during games.** Put MP3 files in `/music` on the SD card or one folder below it. Hold HOME and press R to open Music. Press L to return to the panel or B to close it while playback continues. Select the timeline to seek in 10-second steps, or drag it. The player has its own volume, shuffle and single-track repeat. The playlist holds up to 512 files or 64 KiB of paths. Reopen the tab to refresh it.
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

When migrating, onyxshell backs up a recognized legacy Kefir override in `config/onyxshell` after Onyx Box maps its first NRO. Unrecognized files are left alone.

Use emuMMC and keep a way back. Removing the three overrides above restores the stock menu. Remove Onyx Box separately in the stock Data Management menu after disabling onyxshell. If the interface fails to start twice in a row, onyxcore switches back to the stock menu by itself; onyxoverlay does the same for the system overlay.

Custom backgrounds go in `sd:/config/onyxshell/backgrounds`: PNG or JPG pictures, or WebP (animated works too). To turn a video or GIF into an animated WebP on your PC:

```sh
ffmpeg -i input.mp4 -vf "fps=30,scale=1280:-2" -loop 0 -c:v libwebp_anim -quality 80 background.webp
```

## Installation

You need a Switch running [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere) on emuMMC. onyxshell is tested on firmware 23.6 with Atmosphère 1.12.3 (Kefir). Running homebrew through Onyx Box also needs signature patches.

### One click (Windows)

1. Download `onyxshell-<version>.zip` from the [latest release](https://github.com/dmhol/onyxshell/releases/latest) and extract it into an empty folder.
2. On the Switch, start an FTP server: Sphaira with FTP turned on, or ftpd. Note the IP address it shows.
3. Run `install.bat` and enter that IP address. The installer remembers it in `switch-ip.txt` for next time.
4. Restart the Switch.

`install.bat` uploads each file under a temporary name and renames it once the upload is complete, so a dropped connection never leaves a broken file behind. If the files are missing from the folder, it downloads the latest release itself. The default FTP port is 5000; for another one run `install.bat -Port 21`.

### Manual

Copy the files with a card reader, Hekate's USB mass storage mode or any FTP client. Create the folders that don't exist yet.

| Release file | Copy to |
| --- | --- |
| `onyxcore.nsp` | `sd:/atmosphere/contents/0100000000001000/exefs.nsp` |
| `onyxoverlay.nsp` | `sd:/atmosphere/contents/010000000000100C/exefs.nsp` |
| `onyxloader.nsp` | `sd:/atmosphere/contents/0100000000001009/exefs.nsp` and `sd:/config/onyxshell/onyxloader.nsp` |
| `onyxshell.nro` | `sd:/config/onyxshell/onyxshell.nro` |
| `onyxshell-switcher.nro` | `sd:/switch/onyxshell/onyxshell.nro` |

In `atmosphere/contents` every file is named `exefs.nsp`. If one of those folders already has `exefs.nsp.off`, delete it. Restart the Switch.

### Updating

Settings › System › Check for updates shows when a new release is out. onyxshell also checks once a day on its own when the console is online. To update, extract the new release ZIP into an empty folder and run `install.bat` again. If the interface is open during the upload, it saves the new version as `onyxshell.nro.new` and picks it up at the next start.

### Going back to the stock menu

Settings › HOME menu › Restart to the original menu. This turns off every part and restarts. To come back, open hbmenu, start the onyxshell app and press A. To remove onyxshell completely, delete the three `atmosphere/contents` folders from the table above and `sd:/config/onyxshell`.

## FAQ

**The console shows the stock menu again after an update or a crash.**
If the interface fails to start twice in a row, onyxcore switches back to the stock menu so the console stays usable; the system overlay does the same. Start the onyxshell app in hbmenu to turn it back on, and keep the logs from `sd:/config/onyxshell` if you want to report the problem.

**What if a firmware update removes the HOME override?**

Check firmware compatibility, then open Onyx Shell in hbmenu and press A to restore missing components and restart.

**Does it work with Kefir, Ultrahand and Tesla?**
Yes. onyxshell doesn't touch their files. Ultrahand and Tesla overlays keep working next to the onyxshell control panel.

**Where is the Mii editor?**
onyxloader lives in the Mii editor's slot, so the editor isn't available while onyxshell is installed.

**Why doesn't a homebrew app start as a full application?**
Onyx Box, which runs homebrew with application memory, is an unsigned title and needs signature patches. Without them, choose **As applet** for the app instead: it runs with less memory, the way hbmenu runs it.

**Can I use it on sysMMC?**
The files in `atmosphere/contents` apply to whatever boots with Atmosphère. Use emuMMC and keep your sysMMC stock.

**Does onyxshell download or install updates by itself?**
No. It only asks GitHub for the latest version number once a day and tells you. You install updates yourself with `install.bat` or by hand.

**Do I need a PC?**
Only to install. With a card reader or Hekate's USB mode you can copy the files from any computer, including a Mac or Linux machine.

## Onyx Bridge

Use a Windows PC to inspect the running shell, take screenshots, test navigation, manage SD files, check RAM usage and send a new UI build over the local network. The bridge is off by default. See the [MCP setup and tool reference](docs/mcp.md) for pairing, permissions and recovery.

## Build

Install Python 3 and [devkitPro](https://devkitpro.org/wiki/Getting_Started) with the Switch toolchain, then:

```sh
pacman -S switch-dev switch-zlib switch-mpg123 switch-sdl2 switch-sdl2_image switch-libwebp switch-mesa switch-glad switch-libdrm_nouveau
make                      # onyxshell.nro
make -C core              # onyxcore.nsp
make -C loader            # onyxloader.nsp
make -C overlay           # onyxoverlay.nsp
make -C switcher          # recovery NRO, built after the four components above
```

Copy the four files to the places in the table above. Put `switcher/onyxshell.nro` in `sd:/switch/onyxshell/` for recovery from hbmenu. `tools/home.py install` builds everything and copies it over FTP.

### 32-bit homebrew

Standard builds include hbl32. The two files in `third_party/hbl32` came from [Kefir Hub](https://github.com/rashevskyv/kefir-hub/tree/fc35891e1ec333c96a36bfc2389314bbd16b9bf1/assets/embed/hbl32) and match [Sphaira's binaries](https://github.com/ITotalJustice/sphaira/tree/a0cbc42b85fd47c59b349ee720a50c134260de2d/assets/embed/hbl32). The build checks both SHA-256 hashes, sets the Onyx Box title ID in a copy of the metadata and includes the [hbl32 license](third_party/hbl32/LICENSE.md) in RomFS.

ARM32 homebrew runs in application mode through a temporary Onyx Box ExeFS override. The shell checks file hashes before removing the override. Existing third-party overrides block the launch.

## License

[GPLv3](LICENSE).

Uses [NanoVG](https://github.com/memononen/nanovg) (zlib), [stb](https://github.com/nothings/stb) (public domain / MIT) and the Onest font (SIL Open Font License). The overlay uses [libmpg123](https://www.mpg123.de/) (LGPL 2.1) to decode MP3 audio. libnx, SDL2, libwebp and Mesa are provided by devkitPro under their own licenses.
