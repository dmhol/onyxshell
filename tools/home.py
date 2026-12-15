"""onyxshell як HOME-меню на консолі, по FTP (Sphaira має бути відкрита з увімкненим FTP).

На місці qlaunch стоїть ядро onyxcore (core/, без екрана); інтерфейс — onyxshell.nro у config/onyxshell,
його ядро запускає окремим вікном через onyxloader: ядро на мить запуску віддає системі код onyxloader
(config/onyxshell/onyxloader.nsp) для слоту редактора Mii — постійно цей слот не займаємо, редактор Mii для ігор справжній. Панель керування, вікно живлення,
індикатори, сповіщення й екран запуску гри — onyxoverlay на місці системного оверлея (010000000000100C).

  python tools/home.py status    — що зараз лежить на SD
  python tools/home.py install   — зібрати HOME-збірку, залити ресурси і exefs.nsp (заміна вмикається після перезавантаження)
  python tools/home.py off       — після перезавантаження все стандартне: меню і системний оверлей (exefs.nsp -> .off)
  python tools/home.py on        — знову onyxshell і onyxoverlay (.off -> exefs.nsp)
  python tools/home.py remove    — прибрати заміну повністю
  python tools/home.py overlay-off / overlay-on — лише системний оверлей: стандартний / наш (ядро й меню лишаються)

Без FTP заміну прибирає Hekate: Tools -> USB Tools -> SD Card, і з ПК видалити atmosphere/contents/0100000000001000
і 010000000000100C (або перейменувати в них exefs.nsp на exefs.nsp.off).
Atmosphère-папка contents спільна для emuMMC і sysMMC з CFW; на цій консолі sysMMC завантажується лише стоковим.
"""
import ftplib, io, os, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOST = os.environ.get("SWITCH_IP", "192.168.1.206")   # IP консолі; FTP з Sphaira
PORT = int(os.environ.get("SWITCH_FTP_PORT", "5000"))
BASH = r"C:\App\devkitPro\msys2\usr\bin\bash.exe"
NSP = os.path.join(ROOT, "core", "onyxcore.nsp")
UI_NRO = os.path.join(ROOT, "onyxshell.nro")
UI_REMOTE = "/config/onyxshell/onyxshell.nro"
DIR = "/atmosphere/contents/0100000000001000"
LDIR = "/atmosphere/contents/0100000000001009"   # onyxloader постійно в слоті редактора Mii — через нього запускається інтерфейс
LOADER_REMOTE = "/config/onyxshell/onyxloader.nsp"   # onyxloader тепер тут: ядро віддає його системі лише на мить запуску
OVL = "/atmosphere/contents/010000000000100C/exefs.nsp"   # onyxoverlay — на місці системного оверлея
PARTS = [(DIR + "/exefs.nsp", DIR + "/exefs.nsp.off"), (OVL, OVL + ".off")]
ON, OFF, TMP = DIR + "/exefs.nsp", DIR + "/exefs.nsp.off", DIR + "/exefs.nsp.tmp"
RES = "/config/onyxshell/res"   # старі ресурси на SD (до того, як шрифти й іконки переїхали в romfs) — прибираємо
RES_FILES = [("fonts", n) for n in ("Onest-Regular.ttf", "Onest-Medium.ttf", "Onest-SemiBold.ttf", "OFL.txt")] + \
            [("icons", n + ".png") for n in ("album", "bell", "controller", "homebrew", "kefir", "library", "power", "search", "settings", "sliders")]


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
    ui = size(f, UI_REMOTE)
    if on is not None:
        state = "УВІМКНЕНО: після перезавантаження стартує onyxshell"
    elif off is not None:
        state = "вимкнено: стартує оригінальне меню (є exefs.nsp.off)"
    else:
        state = "не встановлено: стартує оригінальне меню"
    print("HOME-меню:", state)
    pon, poff = PARTS[1]
    print("onyxoverlay:", "увімкнено" if size(f, pon) is not None else "вимкнено (.off)" if size(f, poff) is not None else "не встановлено")
    print("onyxloader:", "на місці (config/onyxshell)" if size(f, LOADER_REMOTE) is not None else "НЕМАЄ")
    print("  слот редактора Mii:", "onyxloader" if size(f, LDIR + "/exefs.nsp") is not None else "НЕМАЄ (інтерфейс не запуститься)")
    print("Інтерфейс:", f"на місці ({ui} байт)" if ui else "НЕМАЄ — ядро поверне стандартне меню")
    return on, off, ui


def build():
    root_posix = "/" + ROOT[0].lower() + ROOT[2:].replace("\\", "/")
    for what, cmd, out in (("onyxcore", f"cd '{root_posix}/core' && make -j8 2>&1", NSP),
                           ("onyxloader", f"cd '{root_posix}/loader' && make -j8 2>&1", os.path.join(ROOT, "loader", "onyxloader.nsp")),
                           ("onyxoverlay", f"cd '{root_posix}/overlay' && make -j8 2>&1", os.path.join(ROOT, "overlay", "onyxoverlay.nsp")),
                           ("програма повернення", f"cd '{root_posix}/switcher' && make -j8 2>&1", os.path.join(ROOT, "switcher", "onyxshell.nro")),
                           ("інтерфейс", f"cd '{root_posix}' && make -j8 2>&1", UI_NRO)):
        r = subprocess.run([BASH, "-lc", cmd], capture_output=True, text=True, encoding="utf-8", errors="replace")
        if r.returncode != 0 or not os.path.exists(out):
            print(r.stdout[-3000:])
            sys.exit(f"{what}: збірка не вдалась.")
        print(f"зібрано {os.path.basename(out)}, {os.path.getsize(out)} байт")


def install(f):
    build()
    put(f, UI_NRO, UI_REMOTE + ".tmp")           # інтерфейс — раніше за ядро: без нього ядро повертає стандартне меню
    try:
        if size(f, UI_REMOTE) is not None:
            f.delete(UI_REMOTE)
        f.rename(UI_REMOTE + ".tmp", UI_REMOTE)
        print("інтерфейс на місці (config/onyxshell/onyxshell.nro)")
    except ftplib.error_perm:
        # інтерфейс зараз працює і тримає свій файл відкритим: кладемо поруч, ядро підставить при наступному старті
        if size(f, UI_REMOTE + ".new") is not None:
            f.delete(UI_REMOTE + ".new")
        f.rename(UI_REMOTE + ".tmp", UI_REMOTE + ".new")
        print("інтерфейс зараз відкритий: нова версія лежить як onyxshell.nro.new, ядро поставить її після перезавантаження")
    mkdirs(f, DIR)
    put(f, NSP, TMP)                             # повний файл під тимчасовою назвою, потім одним перейменуванням
    for p in (ON, OFF):
        if size(f, p) is not None:
            f.delete(p)
    f.rename(TMP, ON)
    # onyxloader: у config/onyxshell; ядро віддає його системі лише на мить запуску (редактор Mii лишається справжнім)
    loader = os.path.join(ROOT, "loader", "onyxloader.nsp")
    if os.path.exists(loader):
        put(f, loader, LOADER_REMOTE + ".tmp")
        if size(f, LOADER_REMOTE) is not None:
            f.delete(LOADER_REMOTE)
        f.rename(LOADER_REMOTE + ".tmp", LOADER_REMOTE)
        # onyxloader постійно в слоті редактора Mii: на Kefir зареєстрований код не працює, тож інтерфейс запускається через цей слот
        # (редактор Mii для ігор віддаємо — так вирішив користувач). Ядро бачить цей файл і одразу йде цим шляхом.
        mkdirs(f, LDIR)
        put(f, loader, LDIR + "/exefs.nsp.tmp")
        if size(f, LDIR + "/exefs.nsp") is not None:
            f.delete(LDIR + "/exefs.nsp")
        f.rename(LDIR + "/exefs.nsp.tmp", LDIR + "/exefs.nsp")
        print("onyxloader на місці (слот редактора Mii; копія в config/onyxshell)")
    # onyxloader у слоті гри Kefir Hub (форвардер Kefir, ID 05C838DF22834000): .nro з бібліотеки — з пам'яттю гри;
    # без запиту відкриває sdmc:/hbmenu.nro, тобто сам Kefir Hub. Немає такої гри — файл просто не використовується.
    lapp = os.path.join(ROOT, "loader", "onyxloader_app.nsp")
    if os.path.exists(lapp):
        adir = "/atmosphere/contents/05C838DF22834000"
        mkdirs(f, adir)
        put(f, lapp, adir + "/exefs.nsp.tmp")
        for p in (adir + "/exefs.nsp", adir + "/exefs.nsp.off"):
            if size(f, p) is not None:
                f.delete(p)
        f.rename(adir + "/exefs.nsp.tmp", adir + "/exefs.nsp")
        print("onyxloader на місці у слоті гри Kefir Hub (.nro як гра)")
    # onyxoverlay: заміна системного оверлея (overlayDisp). Відкат — home.py off або видалити теку 010000000000100C.
    ovl = os.path.join(ROOT, "overlay", "onyxoverlay.nsp")
    if os.path.exists(ovl):
        odir = "/atmosphere/contents/010000000000100C"
        mkdirs(f, odir)
        put(f, ovl, odir + "/exefs.nsp.tmp")
        for p in (odir + "/exefs.nsp", odir + "/exefs.nsp.off"):
            if size(f, p) is not None:
                f.delete(p)
        f.rename(odir + "/exefs.nsp.tmp", odir + "/exefs.nsp")
        f.storbinary("STOR /config/onyxshell/ovl_guard", io.BytesIO(b"0"))
        old = "/atmosphere/contents/420000000000F1A0"                # стара версія — окрема фонова служба, наша; прибираємо
        for p in (old + "/flags/boot2.flag", old + "/exefs.nsp"):
            if size(f, p) is not None:
                f.delete(p)
        for d in (old + "/flags", old):
            try:
                f.rmd(d)
            except ftplib.all_errors:
                pass
        if size(f, "/switch/.overlays/onyxshell.ovl") is not None:
            f.delete("/switch/.overlays/onyxshell.ovl")
        print("onyxoverlay на місці замість системного оверлея (запрацює після перезавантаження)")
    # програма повернення для hbmenu: вмикає onyxshell назад (меню, оверлей, onyxloader) і перезавантажує
    ret = os.path.join(ROOT, "switcher", "onyxshell.nro")
    if os.path.exists(ret):
        mkdirs(f, "/switch/onyxshell")
        put(f, ret, "/switch/onyxshell/onyxshell.nro")
        print("програма повернення на місці (switch/onyxshell/onyxshell.nro)")
    f.storbinary("STOR /config/onyxshell/boot_guard", io.BytesIO(b"0"))   # запобіжник від циклу падінь — з нуля
    for d, n in RES_FILES:                       # старі ресурси на SD більше не потрібні: шрифти й іконки — у romfs onyxshell.nro
        try:
            f.delete(f"{RES}/{d}/{n}")
        except ftplib.all_errors:
            pass
    print("exefs.nsp на місці. Заміна ввімкнеться після перезавантаження консолі.")


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else "status"
    if cmd not in ("status", "install", "off", "on", "remove", "overlay-off", "overlay-on"):
        sys.exit(__doc__)
    f = connect()
    try:
        if cmd == "install":
            install(f)
        elif cmd in ("overlay-off", "overlay-on"):
            # лише системний оверлей: стандартний (overlay-off) або наш (overlay-on); ядро й меню лишаються нашими
            on, off = OVL, OVL + ".off"
            if cmd == "overlay-off" and size(f, on) is not None:
                if size(f, off) is not None:
                    f.delete(off)
                f.rename(on, off)
            elif cmd == "overlay-on" and size(f, on) is None and size(f, off) is not None:
                f.rename(off, on)
                f.storbinary("STOR /config/onyxshell/ovl_guard", io.BytesIO(b"0"))
            print("Після перезавантаження системний оверлей:", "стандартний" if cmd == "overlay-off" else "onyxoverlay")
        elif cmd == "off":
            # усе своє — вимкнути: HOME-меню й onyxoverlay (системний оверлей); після перезавантаження — стандартні
            if size(f, ON) is None and size(f, OVL) is None:
                print("onyxshell і так вимкнено.")
            else:
                for on, off in PARTS:
                    if size(f, on) is not None:
                        if size(f, off) is not None:
                            f.delete(off)
                        f.rename(on, off)
                print("Вимкнено: після перезавантаження — стандартне меню і системний оверлей.")
        elif cmd == "on":
            if all(size(f, off) is None for on, off in PARTS):
                sys.exit("Нема чого вмикати: спершу install.")
            for on, off in PARTS:
                if size(f, on) is None and size(f, off) is not None:
                    f.rename(off, on)
            f.storbinary("STOR /config/onyxshell/ovl_guard", io.BytesIO(b"0"))
            print("Увімкнено: після перезавантаження — onyxshell з onyxoverlay.")
        elif cmd == "remove":
            for p in (ON, OFF, TMP, LDIR + "/exefs.nsp", LDIR + "/exefs.nsp.off", "/atmosphere/contents/010000000000100C/exefs.nsp", "/atmosphere/contents/010000000000100C/exefs.nsp.off"):
                if size(f, p) is not None:
                    f.delete(p)
            try:
                f.rmd(LDIR)
            except ftplib.all_errors:
                pass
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
