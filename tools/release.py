"""Publish a GitHub release of the current build, so onyxshell on consoles sees the update.

Usage: python tools/release.py [--dry-run]

Builds every part, then creates the release v<version> on dmhol/onyxshell with the
binaries attached. The tag must not exist yet. Needs the GitHub CLI (gh), signed in.
"""
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
REPO = "dmhol/onyxshell"

# file on disk -> name in the release, and where it goes on the SD card
ASSETS = [
    ("onyxshell.nro", "onyxshell.nro", "config/onyxshell/onyxshell.nro"),
    ("core/onyxcore.nsp", "onyxcore.nsp", "atmosphere/contents/0100000000001000/exefs.nsp"),
    ("overlay/onyxoverlay.nsp", "onyxoverlay.nsp", "atmosphere/contents/010000000000100C/exefs.nsp"),
    ("loader/onyxloader.nsp", "onyxloader.nsp", "atmosphere/contents/0100000000001009/exefs.nsp` and `sd:/config/onyxshell/onyxloader.nsp"),
    ("switcher/onyxshell.nro", "onyxshell-switcher.nro", "switch/onyxshell/onyxshell.nro"),
]


def version():
    with open(os.path.join(ROOT, "source", "version.hpp"), encoding="utf-8") as f:
        return re.search(r'NXS_VERSION "([^"]+)"', f.read()).group(1)


def main():
    dry = "--dry-run" in sys.argv
    import home
    home.build()                                  # every part from the current sources (no version bump)
    v = version()
    tag = "v" + v
    if subprocess.run(["gh", "release", "view", tag, "--repo", REPO], capture_output=True).returncode == 0:
        sys.exit(f"{tag} already exists. Build a new version first (tools/deploy.py).")
    stage = os.path.join(ROOT, "build", "release")   # asset names come from file names: copy under the release names
    os.makedirs(stage, exist_ok=True)
    files = []
    for src, name, _ in ASSETS:
        path = os.path.join(ROOT, src)
        if not os.path.exists(path):
            sys.exit(f"missing {src}")
        shutil.copyfile(path, os.path.join(stage, name))
        files.append(os.path.join(stage, name))
    for name in ("install.bat", "install.ps1"):          # one-click FTP installer travels with the files
        shutil.copyfile(os.path.join(ROOT, "install", name), os.path.join(stage, name))
        files.append(os.path.join(stage, name))
    notes = ("**Install:** download every file into one folder, open the FTP server on the Switch and run `install.bat`. "
             "Restart the Switch when it's done. Details and manual steps: "
             f"[Installation](https://github.com/{REPO}#installation).\n\n"
             "Manual install, file by file:\n\n" + "\n".join(
                 f"- `{name}` -> `sd:/{dest}`" for _, name, dest in ASSETS))
    cmd = ["gh", "release", "create", tag, "--repo", REPO, "--title", f"onyxshell {v}", "--notes", notes,
           "--target", "main", *files]
    if dry:
        print(" ".join(cmd))
        return
    subprocess.run(cmd, check=True)
    print(f"published {tag}")


if __name__ == "__main__":
    main()
