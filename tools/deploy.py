"""Піднімає номер версії і збирає інтерфейс onyxshell.nro. Встановлення на консоль — tools/home.py install.
Запуск: python tools/deploy.py"""
import os, re, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASH = r"C:\App\devkitPro\msys2\usr\bin\bash.exe"
NRO = os.path.join(ROOT, "onyxshell.nro")
VFILE = os.path.join(ROOT, "version.txt")


def build():
    os.environ["FWD_PYTHON"] = sys.executable.replace("\\", "/")
    n = int(open(VFILE).read().strip()) + 1
    version, stamp = f"1.0.{n}", time.strftime("%d.%m %H:%M")
    open(VFILE, "w").write(f"{n}\n")
    with open(os.path.join(ROOT, "source", "version.hpp"), "w", encoding="utf-8") as f:
        f.write(f'#pragma once\n#define NXS_VERSION "{version}"\n#define NXS_BUILT "{stamp}"\n')
    mk = os.path.join(ROOT, "Makefile")
    s = open(mk, encoding="utf-8").read()
    s = re.sub(r"^APP_VERSION\t:=\t.*$", f"APP_VERSION\t:=\t{version}", s, flags=re.M)
    open(mk, "w", encoding="utf-8").write(s)
    root_posix = "/" + ROOT[0].lower() + ROOT[2:].replace("\\", "/")
    r = subprocess.run([BASH, "-lc", f"cd '{root_posix}' && rm -f onyxshell.nacp && make -j8 2>&1"],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    errs = [l for l in r.stdout.splitlines() if "error" in l.lower() and "stb_" not in l]
    if r.returncode != 0 or errs:
        print("\n".join(errs) or r.stdout[-3000:])
        sys.exit(1)
    print(f"built {version} ({stamp}), {os.path.getsize(NRO)} bytes")
    return version


def main():
    build()


if __name__ == "__main__":
    main()
