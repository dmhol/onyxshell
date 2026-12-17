<h1 align="center">Onyx Shell</h1>

<p align="center">A clean, dark home screen for the Nintendo Switch.</p>

<p align="center"><b>English</b> · <a href="README.uk.md">Українська</a></p>

Onyx Shell replaces the Switch HOME menu. It looks calm: true black for OLED screens, thin lines, one accent color and smooth motion. You get your games, a control panel and the settings people actually use. Nothing else.

![Onyx Shell home screen](docs/home.png)

![Library and navigation tabs](docs/library.png)

*Edited screenshots. The covers, titles and profile icon are made up.*

## What you get

- **Your games first.** The game you are playing is first in the row, then the ones you played recently. L and R switch between Home, All games, Homebrew and your own collections.
- **Collections.** In the library, press − to create or edit a collection. Press + on a game or app to add it. Deleting a collection does not delete any games.
- **Closing games.** Press X on the running game or app.
- **A control panel over anything.** Hold HOME, press − or swipe in from the right edge. It opens over the menu and over a running game, and the game keeps running. Inside: Wi-Fi, Bluetooth, airplane mode, controllers, volume, brightness and auto-brightness, temperature and free space.
- **Power menu.** Hold the power button for sleep, restart and power off.
- **Music while you play.** Put MP3 files in `sd:/music` (or one folder deeper). Hold HOME and press R. The player has its own volume, shuffle and repeat. A wave runs along the timeline while the track plays. Press B to close the panel, and the music keeps going.
- **Save backups.** Close the game, press + on it in the library and choose Actions → Save data. Backups go to `sd:/dumps` in the same ZIP format DBI and Kefir Hub use. Before a restore, the current save is backed up first.
- **Game storage.** Move games between console memory and microSD, manage updates and DLC, and pick a language per game.
- **Backgrounds.** Settings → Shell → Background opens a full-screen preview. Pick one of the animated backgrounds, one of your own pictures, or any screenshot from the Album. Your own files go in `sd:/config/onyxshell/backgrounds`: PNG, JPG or WebP. Animated WebP works too.
- **New look for system pop-ups.** The volume and brightness bars, short notifications (screenshot saved, charging, low battery) and the game launch screen use the same style.
- **TV mode.** The menu draws at 1280×720 in handheld mode and 1920×1080 on a TV. Games keep their own resolution.
- **Touch or buttons.** Everything works both ways, including the button hints at the bottom.
- **English and Ukrainian.**
- **No copyrighted sounds.** The menu sounds are read from your own console's firmware.

## Installation

You need a Switch with [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere) on emuMMC. Onyx Shell is tested on firmware 23.6 with Atmosphère 1.12.3 (Kefir). To run homebrew as a full application through Onyx Box, you also need signature patches.

### One click (Windows)

1. Download `onyxshell-<version>.zip` from the [latest release](https://github.com/dmhol/onyxshell/releases/latest). Extract it into an empty folder.
2. On the Switch, start an FTP server: Sphaira with FTP turned on, or ftpd. Write down the IP address it shows.
3. Run `install.bat` and type that IP address. It is saved in `switch-ip.txt` for next time.
4. Restart the Switch.

The installer uploads every file under a temporary name and renames it only when the upload is complete. A dropped connection never leaves a broken file. If the files are not next to it, it downloads the latest release by itself. It uses FTP port 5000. For another port, run `install.bat -Port 21`.

### By hand

Copy the files with a card reader, Hekate's USB mode or any FTP client. Create any folders that do not exist yet.

| File from the release | Copy it to |
| --- | --- |
| `onyxcore.nsp` | `sd:/atmosphere/contents/0100000000001000/exefs.nsp` |
| `onyxoverlay.nsp` | `sd:/atmosphere/contents/010000000000100C/exefs.nsp` |
| `onyxloader.nsp` | `sd:/atmosphere/contents/0100000000001009/exefs.nsp` and `sd:/config/onyxshell/onyxloader.nsp` |
| `onyxshell.nro` | `sd:/config/onyxshell/onyxshell.nro` |
| `onyxshell-switcher.nro` | `sd:/switch/onyxshell/onyxshell.nro` |

Every file in `atmosphere/contents` is called `exefs.nsp`. If a folder already has `exefs.nsp.off`, delete it. Then restart the Switch.

### Updating

Onyx Shell checks GitHub once a day when the console is online and tells you when a new version is out. You can also check in Settings → System → Check for updates. It never downloads or installs anything by itself.

To update, extract the new ZIP into an empty folder and run `install.bat` again. If the menu is open during the upload, the new version is saved as `onyxshell.nro.new` and used on the next start.

### Going back to the stock menu

Settings → HOME menu → Restart to the original menu. This turns everything off and restarts the console. To come back, open hbmenu, start the Onyx Shell app and press A.

To remove Onyx Shell completely, delete the three `atmosphere/contents` folders from the table above and the `sd:/config/onyxshell` folder.

## FAQ

**After an update or a crash, the stock menu is back.**
If the menu fails to start twice in a row, onyxcore switches back to the stock menu so the console stays usable. The control panel does the same. Start the Onyx Shell app in hbmenu to turn it back on. If you want to report the problem, keep the logs from `sd:/config/onyxshell`.

**A firmware update removed Onyx Shell.**
Check that the new firmware is supported, then open the Onyx Shell app in hbmenu and press A. It puts the missing parts back and restarts.

**Does it work with Kefir, Ultrahand and Tesla?**
Yes. Onyx Shell does not touch their files. Ultrahand and Tesla keep working next to the Onyx Shell control panel.

**Where is the Mii editor?**
Onyx Shell uses the Mii editor's slot to start its menu, so the editor is not available while Onyx Shell is installed.

**A homebrew app does not start as a full application.**
Full-application mode goes through Onyx Box, which is not signed by Nintendo and needs signature patches. Without them, choose **As applet**. The app then runs with less memory, the same way hbmenu runs it.

**Can I use it on sysMMC?**
The files in `atmosphere/contents` affect whatever boots with Atmosphère. Use emuMMC and keep your sysMMC stock.

**My USB-C to HDMI cable does not show anything on the TV.**
The Switch only sends video to a TV when the adapter also gives it power, the way the dock does. Use an adapter with a USB-C power input and plug the Switch charger into it. A plain cable that works with a laptop is not enough. This is decided by the console itself, not by the menu.

**How do I turn a video or GIF into a background?**
Convert it to animated WebP on your PC, for example with ffmpeg:

```sh
ffmpeg -i input.mp4 -vf "fps=30,scale=1280:-2" -loop 0 -c:v libwebp_anim -quality 80 background.webp
```

**Do I need a PC?**
Only to install. With a card reader or Hekate's USB mode, any computer works, including Mac and Linux.

## How it works

Onyx Shell replaces the system HOME menu and the system overlay. It has four parts:

| Part | Where it lives on the SD card | What it does |
| --- | --- | --- |
| `onyxcore` | `atmosphere/contents/0100000000001000/exefs.nsp` | Runs in place of the HOME menu. It draws nothing. It handles the HOME and power buttons, sleep, games and the Album, and starts the menu you see. |
| `onyxshell.nro` | `config/onyxshell/onyxshell.nro` | The menu you see. |
| `onyxloader` | `atmosphere/contents/0100000000001009/exefs.nsp` | Starts the menu and hbmenu in the Mii editor's slot. |
| `onyxoverlay` | `atmosphere/contents/010000000000100C/exefs.nsp` | Runs in place of the system overlay: control panel, music player, power menu, volume and brightness bars, notifications and the game launch screen. |

On first start, Onyx Shell installs **Onyx Box** (`05A79C42B6E82000`) to the microSD card. Onyx Box runs homebrew with full application memory. It is built on the console from a template, so no key files are needed, but it needs signature patches to start. The running homebrew app shows first on Home and has a green dot in the Homebrew tab. Press A to go back to it or X to close it. Onyx Box itself only appears in the stock menu.

If you had an old Kefir override, Onyx Shell recognizes it and saves a copy in `config/onyxshell` before replacing it. Files it does not recognize are left alone.

Use emuMMC and keep a way back. Deleting the three overrides above brings back the stock menu. After that, delete Onyx Box in the stock menu under Data Management.

## Onyx Bridge

Onyx Bridge connects a Windows PC to the running menu over your local network. You can take screenshots, test navigation, manage SD files, check memory use and send a new build of the menu. It is off by default. See the [setup and tool reference](docs/mcp.md).

## Building

Install Python 3 and [devkitPro](https://devkitpro.org/wiki/Getting_Started) with the Switch toolchain, then:

```sh
pacman -S switch-dev switch-zlib switch-mpg123 switch-sdl2 switch-sdl2_image switch-libwebp switch-mesa switch-glad switch-libdrm_nouveau
make                      # onyxshell.nro
make -C core              # onyxcore.nsp
make -C loader            # onyxloader.nsp
make -C overlay           # onyxoverlay.nsp
make -C switcher          # recovery app, build it after the four parts above
```

Copy the files to the places in the table above. Put `switcher/onyxshell.nro` in `sd:/switch/onyxshell/` so you can recover from hbmenu. `tools/home.py install` builds everything and copies it over FTP.

### 32-bit homebrew

Builds include hbl32. Its two files in `third_party/hbl32` come from [Kefir Hub](https://github.com/rashevskyv/kefir-hub/tree/fc35891e1ec333c96a36bfc2389314bbd16b9bf1/assets/embed/hbl32) and match [Sphaira's](https://github.com/ITotalJustice/sphaira/tree/a0cbc42b85fd47c59b349ee720a50c134260de2d/assets/embed/hbl32). The build checks both SHA-256 hashes, writes the Onyx Box title ID into a copy of the metadata and adds the [hbl32 license](third_party/hbl32/LICENSE.md) to RomFS.

32-bit homebrew runs as a full application through a temporary override of Onyx Box. Onyx Shell checks the file hashes before it removes the override. If a third-party override is already there, the launch is blocked.

## License

[GPLv3](LICENSE).

Uses [NanoVG](https://github.com/memononen/nanovg) (zlib), [stb](https://github.com/nothings/stb) (public domain / MIT) and the Onest font (SIL Open Font License). The overlay uses [libmpg123](https://www.mpg123.de/) (LGPL 2.1) to play MP3 files. libnx, SDL2, libwebp and Mesa come from devkitPro under their own licenses.
