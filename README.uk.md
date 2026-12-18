<h1 align="center">Onyx Shell</h1>

<p align="center">Чисте темне головне меню для Nintendo Switch.</p>

<p align="center"><a href="README.md">English</a> · <b>Українська</b></p>

Onyx Shell замінює HOME-меню Switch. Виглядає спокійно: справжній чорний для OLED-екранів, тонкі лінії, один колір акценту й плавний рух. Тут ваші ігри, панель керування й ті налаштування, якими справді користуються. Більше нічого.

![Головний екран Onyx Shell](docs/home.png)

![Бібліотека і вкладки](docs/library.png)

![Док угорі](docs/home-dock-top.png)

*Знімки відредаговані. Обкладинки, назви й аватар вигадані.*

## Що вміє

- **Останні ігри першими.** Решта бібліотеки, homebrew і ваші колекції — за кнопкою R.
- **Панель поверх гри.** Утримайте HOME: гучність, яскравість, Wi-Fi, навушники, контролери. Гра не ставиться на паузу.
- **Музика під час гри.** MP3 у `sd:/music`, своя гучність, гра звучить далі.
- **Копії збережень.** + на закритій грі → Дії → Збереження. Формат той самий, що в DBI та Kefir Hub.
- **Ігри між пам'яттю й картою**, оновлення, DLC і своя мова для кожної гри — там само, на +.
- **Фон зі скриншота.** Будь-який знімок з Альбому, своя картинка чи анімований WebP.
- **1080p на телевізорі**, а вікна гучності й сповіщень у тому ж стилі.
- **Оновлюється сам.** Раз на день перевіряє новий реліз і завантажує його у фоні. Налаштування → Оболонка → Встановити оновлення.

## Встановлення

Потрібен Atmosphère на emuMMC. Перевірено на прошивці 23.6 з Atmosphère 1.12.3 (Kefir). Для homebrew як повноцінної програми ще потрібні сигпатчі.

**В один клік (Windows).** Завантажте `onyxshell-<версія>.zip` з [останнього релізу](https://github.com/dmhol/onyxshell/releases/latest) і розпакуйте. Увімкніть FTP на Switch (Sphaira чи ftpd), запустіть `install.bat`, введіть IP консолі й перезавантажте її. Оновлення — так само, з новим ZIP.

**Вручну.** Скопіюйте файли й перезавантажте консоль:

| Файл | Куди |
| --- | --- |
| `onyxcore.nsp` | `sd:/atmosphere/contents/0100000000001000/exefs.nsp` |
| `onyxoverlay.nsp` | `sd:/atmosphere/contents/010000000000100C/exefs.nsp` |
| `onyxloader.nsp` | `sd:/atmosphere/contents/0100000000001009/exefs.nsp` і `sd:/config/onyxshell/onyxloader.nsp` |
| `onyxshell.nro` | `sd:/config/onyxshell/onyxshell.nro` |
| `onyxshell-switcher.nro` | `sd:/switch/onyxshell/onyxshell.nro` |

**Назад до стандартного меню.** Налаштування → HOME-меню → Перезавантажити в оригінальне меню. Щоб повернутися, відкрийте **Onyx Box** у стандартному меню (або Onyx Shell у hbmenu) й натисніть A. Щоб видалити повністю, приберіть три теки з `atmosphere/contents` вище і `sd:/config/onyxshell`.

## Питання

**Повернулося стандартне меню.** Якщо меню двічі не запустилося, воно відступає, щоб консоль працювала. Відкрийте Onyx Box у стандартному меню чи Onyx Shell у hbmenu, щоб увімкнути знову.

**Kefir, Ultrahand, Tesla?** Працюють далі. Onyx Shell не чіпає їхніх файлів.

**Де редактор Mii?** Onyx Shell стартує з його місця, тому редактор недоступний.

**Homebrew не запускається як програма.** Потрібні сигпатчі. Без них вибирайте **Як аплет**.

**USB-C → HDMI нічого не показує.** Switch виводить картинку лише через адаптер, який його ще й живить, як док.

**Відео на фон?** Перетворіть на анімований WebP: `ffmpeg -i in.mp4 -vf "fps=30,scale=1280:-2" -loop 0 -c:v libwebp_anim background.webp`

## Збірка

```sh
pacman -S switch-dev deko3d uam switch-zlib switch-mpg123 switch-sdl2 switch-sdl2_image switch-libwebp
make && make -C core && make -C loader && make -C overlay && make -C switcher
```

Меню малює через deko3d. `make` збирає шейдери з `source/dk/shaders` через uam у `romfs/shaders`, тож на консолі нічого не компілюється. SDL2 потрібен лише для розпаковки картинок.

`tools/home.py install` збирає все й копіює через FTP. [Onyx Bridge](docs/mcp.md) дає ПК робити знімки екрана й надсилати збірки на консоль.

[Як влаштована система і чому](docs/architecture.uk.md): процеси, сон, екран блокування і рішення за ними.

`python core/sim/run.py` перевіряє ядро на ПК, без консолі. Справжній код ядра працює з моделлю системи: сон, HOME, екран блокування та ігри у випадковому порядку. Показує чорні екрани, обхід блокування й небезпечний сон. Потрібні Visual Studio Build Tools.

## Ліцензія

[GPLv3](LICENSE). Використовує [NanoVG](https://github.com/memononen/nanovg) з [портом на deko3d від Adubbz](https://github.com/Adubbz/nanovg-deko3d) ([ліцензія](source/dk/LICENSE)), [stb](https://github.com/nothings/stb), шрифт Onest і [libmpg123](https://www.mpg123.de/). 32-бітний homebrew працює через hbl32 з [Kefir Hub](https://github.com/rashevskyv/kefir-hub/tree/fc35891e1ec333c96a36bfc2389314bbd16b9bf1/assets/embed/hbl32) ([ліцензія](third_party/hbl32/LICENSE.md)).
