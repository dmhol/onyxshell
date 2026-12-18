# How Onyx Shell works and why

<p><b>English</b> · <a href="architecture.uk.md">Українська</a></p>

This covers only the system side: the processes, how they talk to each other, sleep, the lock screen and switching between a game and the menu. The [README](../README.md) describes the interface.

Every decision below came from logs on a real console, not from theory. Atmosphère 1.12.3 (Kefir), firmware 23.6, emuMMC.

## Four parts

| Part | Where it lives | What it does |
| --- | --- | --- |
| `onyxcore` | HOME menu slot `0100000000001000` | A system applet with no picture of its own. It takes HOME, sleep and power from the system, starts games, opens the menu window and decides who has the screen. |
| `onyxshell.nro` | `sd:/config/onyxshell/` | The menu itself: graphics (NanoVG on deko3d), library, settings. A separate process the core opens as a library applet. |
| `onyxloader` | Mii editor slot `0100000000001009` | Loads the `.nro` into the library applet window. Gives the menu a 192 MB heap and hands control back to the core when the menu closes. |
| `onyxoverlay` | system overlay slot `010000000000100C` | A layer above everything: control panel, lock screen, black cover, transition cover, game launch screen. Its own CPU renderer in a 14 MB heap. |

### Why the core is separate from the menu

- **Reliability.** The core is small and draws nothing, so graphics, fonts or images can't crash it. If the menu crashes, the core opens it again and the console stays usable.
- **Memory.** The HOME menu slot gets little memory. The menu with graphics, covers and fonts needs about 192 MB. A library applet takes memory from the shared applet pool, so the menu lives there.
- **Safety net.** Two failed starts in a row (`boot_guard`) or three menu crashes before the first frame bring back the stock menu. The console is never left without HOME.

### Why onyxloader loads the menu

The core can't start an `.nro` in another process by itself. So onyxloader sits in the Mii editor slot: the system starts it as an ordinary applet, and it reads the `.nro` from the SD card and jumps into it. On plain Atmosphère the core can serve the loader code itself through the Album slot, with no file in `contents`. That doesn't work on Kefir, so there the loader stays in the Mii editor slot and the Mii editor is unavailable.

A new menu build installed while the old one is open is saved next to it as `onyxshell.nro.new`, and the core swaps it in before the next start. If the new build crashes before its first frame, the core restores the previous one (`onyxshell.nro.previous`).

### Why a separate overlay

The lock screen, control panel and covers must appear instantly and above the game. A cold menu start takes about a second, while the overlay is always running. The stock overlay is replaced completely. It renders on the CPU: a GPU renderer doesn't fit in 14 MB next to the frame buffers.

## How the parts talk

- **Core ↔ menu:** applet storages (`source/homeipc.hpp`). Fixed-size `Msg` messages: events from the core (HOME, sleep, wake) and commands from the menu (start a game, return to the game, sleep).
- **Signals between core, menu and overlay:** service ports (`source/ports.hpp`). Connecting to a port is the signal itself, no data is sent.
  - **Why a bare handle.** We connect with `smGetServiceOriginal` + `svcCloseHandle`, not `smGetService` / `serviceClose`. Those send requests and wait for the other side to accept the session. Two processes knocking on each other hung forever (1.0.242).
  - **Why check first.** We check that a service exists with `AtmosphereHasService`. A plain `smGetService` to a missing service (for example, with the stock overlay installed) waits forever.
  - **Core permissions.** Every port the core receives must be listed in `core/onyxcore.json` → `service_host`. Otherwise sm refuses (`0x1015`), and every sleep lost 0.4 s waiting (1.0.235).
- **Menu sounds.** Only a process in the qlaunch slot can open the stock menu's sound archive. So the core copies `qlaunch.bfsar` to the SD card, and the menu and overlay read the copy.

## The menu closes before a game

When a game starts or you return to one, the menu process exits. HOME starts the menu again each time, in about a second. uLaunch does the same.

We tried a living menu twice, one that hides behind the game and shows in 55–67 ms. Both attempts hung on the console:

- **1.0.258:** HOME, then sleep a second later. The whole system went silent right after the core gave the screen to the game, even the watchdogs in all three processes. The cause wasn't found. Most likely the menu was closing audio and freeing video memory at the moment the screen moved to the game.
- **1.0.259:** after wake the system gave the foreground to the hidden menu, which draws nothing. The overlay couldn't present a lock screen frame and got stuck.
- **Earlier logs:** a frame the menu started while the screen was already moving to the game never finished.

A closed menu has none of these problems. The price is a second per HOME. The living menu patch is kept outside the repository.

**Where the cold start second goes (from the log):**
- about 600 ms before our code runs: the system creates the window and onyxloader reads the program from the SD card. With OpenGL it was 8.8 MB, about 6 MB of it Mesa; on deko3d it is 3.2 MB, and its shaders are compiled at build time, not at start;
- then our code: services 20–60 ms, graphics 135–190 ms, resources 15–50 ms, first frame 180–400 ms.

## Switching between game and menu

Rule: the screen is never empty. Whatever goes away does so under something already drawn.

- **Game to menu (HOME).** The overlay fades the menu background over the game (`COVER`) and answers `COVERED`. Only then does the core take the screen and start the menu. The menu reports `Ready` after its first shown frame, and the cover fades out.
- **Menu to game.** The core creates the game, the overlay covers the menu, and the menu starts closing at the same time. The menu takes over half a second to close and the cover fades in in about 0.15 s, so the menu can't disappear before the cover is opaque. The game starts only once the menu process is gone (1.0.260; before that the core waited for the cover first, which cost 150–230 ms).
- **HOME by two routes.** The system sends HOME both on the general channel and as a hid event. A second press within 0.4 s is dropped.
- **Who has the screen.** Messages 1 and 2 tell the core whether it's in the foreground. While the menu is open, the menu gets these messages instead of the core.

## Sleep

### Never sleep with a suspended game while our menu is on screen

Sleeping with the menu on screen and a suspended game behind it fails once every few sleeps. The screen goes off, wake (message 26) never comes, new attempts get `0x3E880`, and services stop answering. We never found out why. Sleeping with the game on screen has never failed.

So sleep from the menu while a game is running goes like this:
1. The overlay shows black at once (`LOCK`).
2. The menu closes.
3. The core brings the game back and waits for message 2 that it's on screen.
4. After 0.5 s, once the switch has settled, the console sleeps.

After wake the menu opens again.

### Sleep from a game: pause first, then sleep (1.0.263)

With the lock screen on and a game on screen, the core doesn't put the console to sleep straight from the game:
1. The overlay covers the screen with black at once (`LOCK`).
2. The core takes the foreground, and the game pauses exactly as it does for HOME.
3. Once the system confirms with message 1 (or after 1.5 s), the console sleeps. Only the core is in front then, with the menu closed.

Why: before, the game went to sleep on screen and was paused under the lock screen only after wake. It lost the screen at the very moment it was resuming from sleep. Silksong hung for good from this: silence, a frozen frame, and returning from the menu didn't help. Other games coped. Silksong always copes with a HOME pause, and to the game sleep now looks exactly like HOME and back.

### Sleep from the lock screen happens at once (1.0.262)

On the lock screen the game is already paused, only the core is in front and the menu is closed. Before, the core brought the game back before every sleep here too. Now the console sleeps at once, as the stock menu does.

The rule in the first section is only about our menu being on screen: sleeping with just the core in front and the game paused has been tested on the console. If the menu is starting under the lock screen, the route through the game is kept.

### Details

- **Overlay quiet.** Before sleep the core asks the overlay to go quiet (`QUIET`): hide the panel, close audio, release buttons. It sleeps on the `QUIET_OK` answer, or without it after 0.4 s.
- **Transition layer.** Before a sleep with the lock screen on, the core resets the transition layer (`appletInvalidateTransitionLayer`), otherwise the game's last frame flashed before the lock screen.
- **Repeated presses.** A second press while the system is already going to sleep is refused with `0x3E880`. Treating that refusal as "no sleep" is wrong: the lock screen disappeared and a black screen was left. So no new sleep requests are sent for 10 s after a sleep starts.

## Lock screen

The overlay draws the lock screen, not the menu. The menu takes over a second to start, and the lock screen must be there the moment the console wakes.

1. **Before sleep.** The overlay covers the game with black, and the game pauses.
2. **After wake.** The lock screen appears on that black, and the overlay takes the buttons.
3. **Game pause.** The game has been paused since before sleep (see "Sleep from a game"). If the lock screen comes on another way, the core takes the foreground here.
4. **Unlock.** Three presses. Then the core brings the game back, and as soon as message 2 arrives the overlay removes the lock screen (`LOCK_END`).

Without our overlay (with the stock one installed), the menu shows the lock screen.

## Updates

The menu checks the latest GitHub release once a day (`source/update.cpp`) over HTTPS through the system `ssl` service, with the console's own certificates. A newer version is downloaded in the background into `config/onyxshell/update/`, and every file is checked against the SHA-256 digest from the GitHub API. Nothing changes until **Install update**: then the files move into place and the console restarts.

- The menu file is open while the menu runs, so it goes in as `onyxshell.nro.new`, and the core swaps it in on the next start, as for an FTP install.
- The overlay, the loader in the Mii editor slot and the switcher are replaced only where they already exist: a console that kept the stock overlay keeps it.
- All parts come from one release and are installed together, then the console restarts. The core and the menu always run from the same version: they share the message format.

## Diagnostics

- **Logs.** `shell.log` (core and menu), `overlay.log`, `loader.log` in `sd:/config/onyxshell/`. At console start a log over 512 KB becomes `*.old.log` and the older one is deleted.
- **Watchdogs.** Separate threads in the core, menu and overlay log when the main loop has been stuck for over 2 s, and at which step. If all three are silent, the whole system hung, not our process. During sleep the core and overlay watchdogs always report a stop, and that's normal.
- **Core model.** `python core/sim/run.py` builds the real core code on a PC together with a model of the system: sleep, HOME, lock screen, games and menu crashes in random order. It catches an empty screen, a skipped lock screen, two menus at once and sleep with a suspended game while the menu is on screen. Its rules come from console logs. Run it after every core change.

## Known limits

- **Kefir.** The Kefir updater deletes `contents/0100000000001000` and `contents/010000000000100C`. Reinstall Onyx Shell after a Kefir update.
- **onyxforward.** Every start logs `onyxforward title conflict or different version`: the installed Onyx Box program has a conflicting title ID.
- **Menu exit time.** About 350 ms after the menu's last log line go to ending the process (onyxloader unmaps the code, the system destroys the process). This is added to every game launch.
