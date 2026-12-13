"""onyxshell як HOME-меню (qlaunch) на консолі, по FTP (Sphaira має бути відкрита з увімкненим FTP).

  python tools/home.py status    — що зараз лежить на SD
  python tools/home.py install   — зібрати HOME-збірку, залити ресурси і exefs.nsp (заміна вмикається після перезавантаження)
  python tools/home.py off       — після перезавантаження стартує оригінальне меню (exefs.nsp -> exefs.nsp.off)
  python tools/home.py on        — знову onyxshell (exefs.nsp.off -> exefs.nsp)
  python tools/home.py remove    — прибрати заміну повністю (ресурси в config/onyxshell/res лишаються, вони нешкідливі)

Без FTP заміну прибирає Hekate: Tools -> USB Tools -> SD Card, і з ПК видалити atmosphere/contents/0100000000001000.
Atmosphère-папка contents спільна для emuMMC і sysMMC з CFW; на цій консолі sysMMC завантажується лише стоковим.
"""
import ftplib, io, os, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOST = os.environ.get("SWITCH_IP", "192.168.1.206")   # IP консолі; FTP з Sphaira
PORT = int(os.environ.get("SWITCH_FTP_PORT", "5000"))
BASH = r"C:\App\devkitPro\msys2\usr\bin\bash.exe"
NSP = os.path.join(ROOT, "qlaunch.nsp")
DIR = "/atmosphere/contents/0100000000001000"
ON, OFF, TMP = DIR + "/exefs.nsp", DIR + "/exefs.nsp.off", DIR + "/exefs.nsp.tmp"
RES = "/config/onyxshell/res"
# ресурси, без яких HOME-збірка не запуститься (gfx::init не знайде шрифтів)
RES_FILES = [("fonts", n) for n in ("Onest-Regular.ttf", "Onest-Medium.ttf", "Onest-SemiBold.ttf", "OFL.txt")] + \
            [("icons", n) for n in sorted(os.listdir(os.path.join(ROOT, "romfs", "icons")))]


def connect():
    f = ftplib.FTP()
    try:
        f.connect(HOST, PORT, timeout=15)
    except OSError:
        sys.exit(f"Консоль недоступна по FTP ({HOST}:{PORT}). Відкрий Sphaira з увімкненим FTP.")
    f.login()
    return f


def size(f, path):
    try:
        return f.size(path)
    except ftplib.all_errors:
        return None


def mkdirs(f, path):
    cur = ""
    for part in path.strip("/").split("/"):
        cur += "/" + part
        try:
            f.mkd(cur)
        except ftplib.all_errors:
            pass


def put(f, local, remote):
    with open(local, "rb") as fh:
        f.storbinary("STOR " + remote, fh, blocksize=1 << 16)
    if size(f, remote) != os.path.getsize(local):
        sys.exit(f"Розмір не збігся після заливки: {remote}. Нічого не вмикаю.")


def status(f):
    on, off = size(f, ON), size(f, OFF)
    missing = [f"{d}/{n}" for d, n in RES_FILES if size(f, f"{RES}/{d}/{n}") is None]
    if on is not None:
        state = "УВІМКНЕНО: після перезавантаження стартує onyxshell"
    elif off is not None:
        state = "вимкнено: стартує оригінальне меню (є exefs.nsp.off)"
    else:
        state = "не встановлено: стартує оригінальне меню"
    print("HOME-меню:", state)
    print("Ресурси:", "на місці" if not missing else "бракує " + ", ".join(missing))
    return on, off, missing


def build():
    root_posix = "/" + ROOT[0].lower() + ROOT[2:].replace("\\", "/")
    r = subprocess.run([BASH, "-lc", f"cd '{root_posix}' && make QLAUNCH=1 -j8 2>&1"],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0 or not os.path.exists(NSP):
        print(r.stdout[-3000:])
        sys.exit("HOME-збірка не зібралась.")
    print(f"зібрано qlaunch.nsp, {os.path.getsize(NSP)} байт")


def install(f):
    build()
    for d, n in RES_FILES:                       # спершу ресурси: без них меню не стартує
        mkdirs(f, f"{RES}/{d}")
        put(f, os.path.join(ROOT, "romfs", d, n), f"{RES}/{d}/{n}")
    print(f"ресурси залито ({len(RES_FILES)} файлів)")
    mkdirs(f, DIR)
    put(f, NSP, TMP)                             # повний файл під тимчасовою назвою, потім одним перейменуванням
    for p in (ON, OFF):
        if size(f, p) is not None:
            f.delete(p)
    f.rename(TMP, ON)
    f.storbinary("STOR /config/onyxshell/boot_guard", io.BytesIO(b"0"))   # запобіжник від циклу падінь — з нуля
    print("exefs.nsp на місці. Заміна ввімкнеться після перезавантаження консолі.")


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else "status"
    if cmd not in ("status", "install", "off", "on", "remove"):
        sys.exit(__doc__)
    f = connect()
    try:
        if cmd == "install":
            install(f)
        elif cmd == "off":
            if size(f, ON) is None:
                print("onyxshell і так не стартує як HOME-меню.")
            else:
                if size(f, OFF) is not None:
                    f.delete(OFF)
                f.rename(ON, OFF)
                print("Вимкнено: після перезавантаження — оригінальне меню.")
        elif cmd == "on":
            if size(f, ON) is not None:
                print("Уже ввімкнено.")
            elif size(f, OFF) is None:
                sys.exit("Нема чого вмикати: спершу install.")
            else:
                f.rename(OFF, ON)
                print("Увімкнено: після перезавантаження — onyxshell.")
        elif cmd == "remove":
            for p in (ON, OFF, TMP):
                if size(f, p) is not None:
                    f.delete(p)
            try:
                f.rmd(DIR)
            except ftplib.all_errors:
                pass
            print("Заміну прибрано: після перезавантаження — оригінальне меню.")
        status(f)
    finally:
        f.quit()


if __name__ == "__main__":
    main()
