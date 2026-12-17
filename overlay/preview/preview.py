"""Перегляд onyxoverlay на ПК.

python overlay/preview/preview.py [обкладинка.jpg]

Збирає справжній код оверлея компілятором Visual Studio (заглушки системи — host/switch.h), малює кадри
(панель, «Закрити гру?», сповіщення, вікно живлення, індикатор гучності, плашка, екран запуску) і кладе їх
на умовний фон гри: overlay/preview/out/*.png.
"""
import os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
VCVARS = r"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
W, H = 520, 720


def fonts():
    """Шрифти для ПК — ті самі Onest, що й в оверлеї (у збірці для консолі їх вбудовує bin2o)."""
    for name in ("onest_medium", "onest_semibold"):
        data = open(os.path.join(ROOT, "data", name + ".ttf"), "rb").read()
        out = os.path.join(HERE, "host", name + "_ttf.h")
        with open(out, "w") as f:
            f.write(f"#pragma once\nstatic const unsigned char {name}_ttf[] = {{")
            f.write(",".join(str(b) for b in data))
            f.write(f"}};\nstatic const unsigned int {name}_ttf_size = {len(data)};\n")


def build():
    os.makedirs(os.path.join(HERE, "out"), exist_ok=True)
    src = os.path.join(HERE, "preview.cpp")
    exe = os.path.join(HERE, "out", "preview.exe")
    inc = [os.path.join(HERE, "host"), os.path.join(ROOT, "..", "source", "nanovg"), os.path.join(ROOT, "build")]
    cmd = (f'call "{VCVARS}" >nul && cl /nologo /std:c++20 /O2 /EHsc /utf-8 /W0 /D_USE_MATH_DEFINES /D_CRT_SECURE_NO_WARNINGS '
           + " ".join(f'/I"{i}"' for i in inc) + f' "{src}" /Fe"{exe}" /Fo"{os.path.join(HERE, "out")}\\\\"')
    r = subprocess.run(cmd, shell=True, capture_output=True, text=True, errors="replace")
    if r.returncode != 0:
        print(r.stdout[-6000:], r.stderr[-2000:])
        sys.exit("збірка перегляду не вдалась")
    return exe


def compose():
    from PIL import Image, ImageDraw
    out = os.path.join(HERE, "out")
    bg = Image.new("RGB", (1280, 720))
    d = ImageDraw.Draw(bg)
    for y in range(720):                                       # умовна гра під оверлеєм
        t = y / 720
        d.line([(0, y), (1280, y)], fill=(int(29 + 20 * t), int(42 - 10 * t), int(51 - 25 * t)))
    for f in sorted(os.listdir(out)):
        if f.endswith(".rgba4444"):                              # запасний шлях: повний кадр 1280×720 у 16 бітах
            raw = open(os.path.join(out, f), "rb").read()
            px = bytearray()
            for i in range(0, len(raw), 2):
                v = raw[i] | raw[i + 1] << 8
                px += bytes(((v & 15) * 17, (v >> 4 & 15) * 17, (v >> 8 & 15) * 17, (v >> 12) * 17))
            layer = Image.frombytes("RGBA", (1280, 720), bytes(px))
            img = bg.copy(); img.paste(layer, (0, 0), layer); img.save(os.path.join(out, f[:-9] + ".png"))
            os.remove(os.path.join(out, f))
            continue
        if not f.endswith(".rgba"):
            continue
        raw = open(os.path.join(out, f), "rb").read()
        layer = Image.frombytes("RGBA", (1280, 720), raw)
        img = bg.copy()
        img.paste(layer, (0, 0), layer)
        img.save(os.path.join(out, f[:-5] + ".png"))
        os.remove(os.path.join(out, f))


if __name__ == "__main__":
    fonts()
    exe = build()
    cover = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "..", "icon.jpg")
    r = subprocess.run([exe, cover], cwd=HERE, capture_output=True, text=True)
    print(r.stdout, r.stderr)
    r = subprocess.run([exe, cover], cwd=HERE, capture_output=True, text=True, env={**os.environ, "ONYX_FALLBACK": "1"})   # запасний шлях
    print(r.stdout, r.stderr)
    compose()
    print("готово:", os.path.join(HERE, "out"))
