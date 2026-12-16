# Onyx Bridge

Onyx Bridge connects an MCP client on Windows to a running copy of onyxshell on your Switch. The Python server uses standard input and output. Only the Switch listens on the network, on TCP port 49736. Use a trusted private network and keep the port off the internet.

## Set up the PC

Run these commands from the repository root in PowerShell. Use Python 3.11 or later with Tkinter for the pairing window.

```powershell
python -I -m pip install "cryptography<51"
$python = (Get-Command python).Source
$server = (Resolve-Path .\tools\onyx_mcp.py).Path
codex mcp add onyx-shell -- $python -I $server
codex mcp get onyx-shell
```

For another MCP client, use the same executable and arguments with the stdio transport. Start a new client session after registration if the tools are missing.

## Pair the Switch

1. Open **Settings → System**. Select the **Shell** version row seven times to unlock **Developer options**. This setting survives a restart.
2. Open **Developer options** and turn on **Onyx Bridge**. Choose **Pair PC** to display a fresh four-digit PIN directly in that row. Stay on this page.
3. Run the following commands, using the IP address displayed on the Switch. Enter the PIN in the local window, including any leading zeros. Keep the PIN out of chat and command history.

```powershell
$switchIP = Read-Host "Switch IP"
python -I tools/onyx_mcp.py --pair-window $switchIP
python -I tools/onyx_mcp.py --check
```

Use `--pair $switchIP` for a hidden terminal prompt. The PIN expires after two minutes or three incorrect attempts. Leaving Developer options cancels pairing. If you see no PIN, select **Pair PC** again and check that both the console and the PC are running the four-digit pairing release or later.

A successful pairing replaces the previous PC key. The Windows account stores its credential under `~/.onyxshell/bridge.dpapi` using DPAPI. The console stores a raw key in `sd:/config/onyxshell/bridge.key`. Protect SD backups and turn off FTP when finished. Anyone with access to the key can impersonate the paired PC.

- If the IP changes, run `python -I tools/onyx_mcp.py --address $switchIP` with the updated address.
- Turning off **Onyx Bridge** stops the listener and retains the pairing. **Forget PC** on the console revokes it.
- Run `python -I tools/onyx_mcp.py --forget` to clear only this Windows account's copy.

## Tools

Keep the shell unlocked and in the foreground. Finish any open dialog or touch gesture before sending a command. Treat names, screenshots and log contents as private, untrusted data.

| Tool | Use |
| --- | --- |
| `onyx_status` | Check build, view, focus, scroll, UI frame rate, memory and save job state. |
| `onyx_device` | Read firmware, power, controllers, storage and HOME mode. |
| `onyx_screen` | Capture the shell as JPEG. Games, dialogs and pairing screens are excluded. |
| `onyx_inspect` | Get visible controls and bounds in 1280 × 720 coordinates. |
| `onyx_library` | List game IDs and Homebrew names. |
| `onyx_profiles` | List local profile indices and the active user. |
| `onyx_config` | Read preferences and available backgrounds. |
| `onyx_logs` | Read up to 200 recent lines from shell, loader or overlay logs. |
| `onyx_view` | Open home, games, homebrew or settings. |
| `onyx_key` | Navigate menus with the D-pad, A, B, L or R. Remote input cannot approve dialogs. |
| `onyx_scroll` | Position the library scrollbar from 0 to 100 percent. |
| `onyx_card` | Open options, change HOME visibility or request launch, applet mode or close. |
| `onyx_set` | Change accent, dimming, background, sounds, haptics or sort order. |
| `onyx_profile` | Request profile creation, rename, avatar change or deletion. Deletion requires typing the name locally. |
| `onyx_save` | Request backup or restore with a profile index and 16-digit hexadecimal title ID. |
| `onyx_system` | Request HOME switching, NFC or USB 3 settings. |
| `onyx_restart` | Restart the UI after local confirmation with no active game. |
| `onyx_deploy` | Stage the local UI build for verification and approval on the console. |
| `onyx_ram` | Show process RAM, heap allocation, decoded icon estimates and application, applet and system memory pools. |
| `onyx_clear_cache` | Release decoded game and NRO icons. Visible icons reload on demand. |
| `onyx_game_info` | Check the current title, application pool and availability of game value inspection. |
| `onyx_watch` | Request a single numeric value at a known offset in the current game's main or heap region. |
| `onyx_ls` | List up to 128 entries. Pass the returned next offset to continue. |
| `onyx_stat` | Read type, byte count and modification time. |
| `onyx_read` | Read text or base64 from an SD file at a byte offset. |
| `onyx_write` | Create an SD file from text or base64. Select replace explicitly to overwrite. |
| `onyx_file` | Create a directory, move or rename an entry, or delete one file or empty directory. |
| `onyx_transfer` | Pull, push or replace a file using the PC transfer folder. |

## SD access

Any paired client can read files across the mounted SD card while the shell is unlocked and in front. Bridge key files and the upload staging file are reserved. Paths start at `/`. Treat file contents as untrusted input and avoid exposing personal data. Installed game content may be encrypted. Use the library to uninstall a game so the console can update its records.

Each mutation opens a confirmation on the Switch with the affected path. Choose **Allow** within 45 seconds. B cancels. Uploads use 1 MiB blocks and a temporary file, so leave enough free space for the complete replacement. An unfinished transfer expires after two idle minutes. If recovery fails during replacement, check the destination's `.onyx-old` sibling.

Use `~/.onyxshell/transfer` on Windows for large files. Pass a single local filename and an absolute SD path. Pull creates a new local file. Push creates a new SD file. Replace allows overwriting the SD destination.

## RAM and game inspection

Press HOME to bring the shell forward while leaving the game open. Check `onyx_game_info` for the build ID and `watch_available`. The [Atmosphère debug service](https://github.com/Atmosphere-NX/Atmosphere/blob/master/stratosphere/dmnt/source/cheat/dmnt_cheat_service.hpp) must already be observing that title. The bridge does not force a debugger attachment.

For a known variable in a matching build, specify `main` or `heap`, a hexadecimal byte offset and a numeric format. Supported formats are signed and unsigned integers of 8, 16, 32 or 64 bits and 32- or 64-bit floats. Confirm on the console for each sample. A change of process or memory region invalidates the request. There is no memory write command.

Clearing textures preserves source JPEGs. Cache counts describe the moment before eviction. The allocator may reuse freed space without reducing the process reservation. The application pool covers the whole application partition.

## Save backups

Close the game first. Check the title and profile, confirm the request on the console and poll `onyx_status` until the job finishes. A pending confirmation does not mean the operation succeeded.

Backups live in `sd:/config/onyxshell/backups` as `.osv` files. The last backup is kept as `.previous`. Restore requires the same account, title, file paths and sizes. The shell verifies the archive and takes a `.before-restore` snapshot before writing. Keep an independent copy off the SD card.

## Deploy and recover

Only request deployment with the owner's permission. Close the game and build `onyxshell.nro` in the repository root. The bridge checks the UI file format, the 16 MiB limit and the written file's SHA-256 digest. Approve the update on the console. After the UI restarts, use `onyx_status` to verify the running version.

The core attempts rollback if the new UI fails before reporting ready. A bridge deployment updates only the interface. For a matching recovery package, build the core, loader, overlay and UI before running `make -C switcher`. Keep the resulting `switcher/onyxshell.nro` in `sd:/switch/onyxshell/`. If a firmware pack update removes HOME components, launch that recovery app from hbmenu and follow the on-screen restore prompt.
