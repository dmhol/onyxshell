<h1 align="center">onyxshell</h1>

<p align="center">A clean, dark home screen for the Nintendo Switch.</p>

<p align="center">
  <img src="docs/home-tiles.png" alt="Home screen" width="860">
</p>

onyxshell replaces the look and feel of the Switch home screen with something quieter: true black for OLED panels, thin lines, one accent color and springy motion. Your games, a control panel and the settings you actually use, nothing else.

<p align="center">
  <img src="docs/screen-control-panel.png" alt="Control panel" width="424">
  <img src="docs/screen-settings.png" alt="Settings" width="424">
</p>

## Highlights

- **Your library, front and center.** Games sorted by when you last played them, with total playtime under the one you pick.
- **Control panel.** Swipe down from the top, press `−` or hold HOME for Wi-Fi, Bluetooth, airplane mode, brightness, volume and notifications.
- **Settings in one place.** Internet, profiles, controllers, amiibo, sleep, language, console name, plus the shell's own look.
- **Backgrounds.** Black, animated waves, stars or fog, or your own pictures and animated WebP.
- **Touch and buttons.** Everything works with both, including the hints at the bottom of the screen.
- **English and Ukrainian.**
- **System sounds.** UI sounds come from your console's firmware, so nothing copyrighted ships with the app.

## Install

Requires a Switch running [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere).

1. Build `onyxshell.nro` (see below).
2. Copy it to `sd:/switch/onyxshell/onyxshell.nro`.
3. Open it from hbmenu. For launching games, start hbmenu through a game while holding R, not from the Album.

Custom backgrounds go in `sd:/config/onyxshell/backgrounds`: PNG or JPG pictures, or WebP (animated works too). To turn a video or GIF into an animated WebP on your PC:

```sh
ffmpeg -i input.mp4 -vf "fps=30,scale=1280:-2" -loop 0 -c:v libwebp_anim -quality 80 background.webp
```

## Build

Install [devkitPro](https://devkitpro.org/wiki/Getting_Started) with the Switch toolchain, then:

```sh
pacman -S switch-dev switch-sdl2 switch-sdl2_image switch-sdl2_ttf \
          switch-libwebp switch-mesa switch-glad switch-libdrm_nouveau
make
```

## Replacing the HOME menu (experimental)

`make QLAUNCH=1` produces `qlaunch.nsp`, a build that runs in place of the system HOME menu. It hasn't been tested on hardware yet. Only try it on emuMMC, and know how to undo it before you start: deleting `atmosphere/contents/0100000000001000` from the SD card brings the stock menu back.

## License

[GPLv3](LICENSE).

Uses [NanoVG](https://github.com/memononen/nanovg) (zlib), [stb](https://github.com/nothings/stb) (public domain / MIT) and the Onest font (SIL Open Font License). libnx, SDL2, libwebp and Mesa are provided by devkitPro under their own licenses.
