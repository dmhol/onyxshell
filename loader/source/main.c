// onyxloader — завантажувач .nro для onyxshell.
//
// Режим аплета для інтерфейсу та окремий застосунок onyxforward для Homebrew.
// Завантажувач кладе .nro у свою пам'ять як код і передає йому керування. Коли програма закривається:
//   - попросила запустити наступну (envSetNextLoad, як робить hbmenu) — запускаємо її;
//   - це була «дочірня» програма — повертаємось до першої (як hbl повертається до hbmenu);
//   - це була перша — закриваємось, і на екран повертається onyxshell.
// Без запиту (редактор Mii відкрила гра за старої установки) нічого не вантажимо і одразу закриваємось.
// Onyx Box (режим застосунку), відкритий без запиту зі стандартного HOME-меню, запускає програму повернення в onyxshell
// (та сама, що в hbmenu; вона сама питає підтвердження).

#include <switch.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "../../source/homeswitch.h"

#define REQUEST_FILE "sdmc:/config/onyxshell/launch.txt"
#define APP_REQUEST_FILE "sdmc:/config/onyxshell/launch_app.txt"
#define RETURN_NRO "sdmc:/switch/onyxshell/onyxshell.nro"
static bool g_app;                 // запущені як гра (не в слоті редактора Mii)
#define LOG_FILE     "sdmc:/config/onyxshell/loader.log"

static const char g_notice[] = "onyxloader\0onyxshell .nro loader";

// Шляхи й аргументи. Буфери наступного запуску пише сама програма через envSetNextLoad (розміри — як чекає libnx).
static char g_firstPath[512], g_firstArgv[2048];   // те, що попросив onyxshell
static char g_curPath[512];
static char g_argv[2048];
static char g_nextPath[512], g_nextArgv[2048];

u64 g_nroAddr = 0;                 // адреса завантаженої програми; її читає обробник винятків у entry.s
static u64 g_nroSize = 0;
static NroHeader g_hdr;            // заголовок поточної програми — щоб потім зняти її з пам'яті
Result g_lastRet = 0;              // що повернула програма; пише entry.s

static Handle g_proc = INVALID_HANDLE;
static void*  g_heap;
static size_t g_heapSize;
static u8     g_savedTls[0x100];
static u128   g_userIdStorage;
static bool   g_sameProcessCodeMemory;

void NX_NORETURN onyxEnter(const ConfigEntry* entries, u64 thread, u64 entry);   // entry.s

// Мінімум служб: кожна відкрита сесія — пам'ять, якої не дістанеться програмі.
u32  __nx_fs_num_sessions = 1;
u32  __nx_fsdev_direntry_cache_size = 1;
bool __nx_fsdev_support_cwd = false;
u32  __nx_applet_type = AppletType_None;           // служба applet потрібна лише наприкінці, щоб закритися

void __libnx_initheap(void) {
    static char inner[0x40000];                   // своїй кучі — 256 КБ (потік, SD-карта); уся інша пам'ять — програмі
    extern char* fake_heap_start;
    extern char* fake_heap_end;
    fake_heap_start = inner;
    fake_heap_end   = inner + sizeof inner;
}

void __appInit(void) {
    if (R_FAILED(smInitialize())) diagAbortWithResult(MAKERESULT(Module_HomebrewLoader, 1));
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysFirmwareVersion fw;
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw)))
            hosversionSet((detectMesosphere() ? BIT(31) : 0) | MAKEHOSVERSION(fw.major, fw.minor, fw.micro));
        setsysExit();
    }
    if (R_FAILED(fsInitialize())) diagAbortWithResult(MAKERESULT(Module_HomebrewLoader, 2));
}

void __appExit(void) {
    fsExit();
    smExit();
}

void __wrap_exit(void) { diagAbortWithResult(MAKERESULT(Module_HomebrewLoader, 39)); }

// ---------- журнал (дописуємо; щоб бачити, що сталося, без відладчика) ----------
static void logLine(const char* a, const char* b, u32 rc) {
    int fd = open(LOG_FILE, O_WRONLY | O_CREAT | O_APPEND);
    if (fd < 0) return;
    char num[12] = "0x";
    for (int i = 0; i < 8; i++) num[2 + i] = "0123456789ABCDEF"[(rc >> (28 - 4 * i)) & 15];
    write(fd, a, strlen(a));
    if (b) { write(fd, " ", 1); write(fd, b, strlen(b)); }
    write(fd, " ", 1); write(fd, num, 10); write(fd, "\n", 1);
    close(fd);
}

// ---------- закритися й повернути екран тому, хто відкрив ----------
static void logRc(const char* what, Result rc) {
    if (R_SUCCEEDED(fsdevMountSdmc())) { logLine(what, NULL, rc); fsdevUnmountAll(); }
}

static void NX_NORETURN finish(void) {
    // Програма вже закрила свої служби. Відкриваємо службу applet як «вікно» і кажемо системі, що ми завершились.
    // Гра (режим застосунку) просто завершує процес — HOME-меню бачить це саме.
    extern u32 __nx_applet_exit_mode;
    if (!g_app) {
        __nx_applet_type = AppletType_LibraryApplet;
        if (R_SUCCEEDED(smInitialize())) {
            if (R_SUCCEEDED(appletInitialize())) {
                __nx_applet_exit_mode = 1;              // appletExit -> ExitProcessAndReturn
                appletExit();
            }
        }
    }
    svcExitProcess();
    __builtin_unreachable();
}

static void NX_NORETURN fail(int code) {
    logLine("fail", g_curPath, (u32)code);
    finish();
}

// ---------- запит від onyxshell ----------
// Основний шлях: ядро onyxcore віддає нас системі лише на мить запуску і передає шлях як аргумент програми
// (ldr:shel SetProgramArguments): argv[1] — .nro, яку треба запустити.
static bool requestFromArgs(int argc, char** argv) {
    if (argc < 2 || !argv[1] || !argv[1][0] || strlen(argv[1]) >= sizeof g_firstPath) return false;
    strcpy(g_firstPath, argv[1]);
    if (strchr(g_firstPath, ' ')) { g_firstArgv[0] = '"'; strcpy(g_firstArgv + 1, g_firstPath); strcat(g_firstArgv, "\""); }
    else strcpy(g_firstArgv, g_firstPath);                // argv[0] програми — її власний шлях
    if (R_SUCCEEDED(fsdevMountSdmc())) { logLine("request (args)", g_firstPath, 0); fsdevUnmountAll(); }
    return true;
}

// Запасний шлях (стара установка: onyxloader постійно на місці редактора Mii): файл-запит на SD.
static bool readRequest(void) {
    if (R_FAILED(fsdevMountSdmc())) return false;
    char buf[2600];
    const char* req = g_app ? APP_REQUEST_FILE : REQUEST_FILE;
    int fd = open(req, O_RDONLY), n = -1;
    if (fd >= 0) { n = read(fd, buf, sizeof buf - 1); close(fd); unlink(req); }   // запит одноразовий
    if (n <= 0) { fsdevUnmountAll(); return false; }
    buf[n] = 0;
    char* line2 = strchr(buf, '\n');
    if (line2) { *line2++ = 0; char* e = strchr(line2, '\n'); if (e) *e = 0; }
    size_t l = strlen(buf);
    if (l && buf[l - 1] == '\r') buf[--l] = 0;
    if (!l || l >= sizeof g_firstPath) { fsdevUnmountAll(); return false; }
    memcpy(g_firstPath, buf, l + 1);
    if (line2 && *line2) {
        size_t a = strlen(line2);
        if (a && line2[a - 1] == '\r') line2[--a] = 0;
        if (a >= sizeof g_firstArgv) a = sizeof g_firstArgv - 1;
        memcpy(g_firstArgv, line2, a); g_firstArgv[a] = 0;
    } else {
        strcpy(g_firstArgv, g_firstPath);       // argv[0] — шлях самої програми
    }
    logLine("request", g_firstPath, 0);
    fsdevUnmountAll();
    return true;
}

// Onyx Box без запиту: зараз стандартне меню (onyxshell вимкнений) — відкрити програму повернення
static bool requestReturn(void) {
    if (R_FAILED(fsdevMountSdmc())) return false;
    const bool ok = homeswState() == 0 && access(RETURN_NRO, F_OK) == 0;
    if (ok) {
        strcpy(g_firstPath, RETURN_NRO);
        strcpy(g_firstArgv, RETURN_NRO);
        logLine("request (stock HOME)", g_firstPath, 0);
    }
    fsdevUnmountAll();
    return ok;
}

// ---------- пам'ять ----------
static void setupHeap(void) {
    u64 total = 0, used = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    u64 size = total > used + 0x200000 ? (total - used - 0x200000) & ~0x1FFFFFULL : 0;
    // Пул спільний з HOME-меню: якщо стільки не дають, пробуємо менше.
    for (; size >= 0x2000000; size -= 0x200000) {
        void* addr = NULL;
        if (R_SUCCEEDED(svcSetHeapSize(&addr, size)) && addr) { g_heap = addr; g_heapSize = size; return; }
    }
    diagAbortWithResult(MAKERESULT(Module_HomebrewLoader, 9));
}

// Пам'ять під кожну програму окремо. Пул спільний з усіма системними вікнами: якщо інтерфейс onyxshell забере все,
// гра не зможе відкрити навіть вікно помилки чи контролерів (і системному оверлею стане тісно). Інтерфейсу вистачає 192 МБ
// (пік ~116 МБ); hbmenu та інші програми отримують усе вільне, як і раніше.
#define UI_NRO   "sdmc:/config/onyxshell/onyxshell.nro"
#define UI_HEAP  (192ULL << 20)
static void heapFor(const char* path) {
    u64 total = 0, used = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    const u64 others = used > g_heapSize ? used - g_heapSize : 0;          // усе, крім кучі
    u64 size = total > others + 0x200000 ? (total - others - 0x200000) & ~0x1FFFFFULL : 0;
    if (strcmp(path, UI_NRO) == 0 && size > UI_HEAP) size = UI_HEAP;
    for (; size >= 0x2000000; size -= 0x200000) {
        void* addr = NULL;
        if (R_SUCCEEDED(svcSetHeapSize(&addr, size)) && addr) { g_heap = addr; g_heapSize = size; return; }
    }
    diagAbortWithResult(MAKERESULT(Module_HomebrewLoader, 9));
}

// Справжній дескриптор власного процесу (потрібен для svcMapProcessCodeMemory): передаємо псевдодескриптор
// самі собі через сесію, і ядро на тому боці видає звичайний.
static void receiveHandle(void* arg) {
    Handle server = (Handle)(uintptr_t)arg;
    void* tls = armGetTls();
    hipcMakeRequestInline(tls);
    s32 idx = 0;
    if (R_FAILED(svcReplyAndReceive(&idx, &server, 1, INVALID_HANDLE, UINT64_MAX)))
        diagAbortWithResult(MAKERESULT(Module_HomebrewLoader, 15));
    HipcParsedRequest r = hipcParseRequest(tls);
    if (r.meta.num_copy_handles != 1) diagAbortWithResult(MAKERESULT(Module_HomebrewLoader, 17));
    g_proc = r.data.copy_handles[0];
    svcCloseHandle(server);
}

static void getOwnProcessHandle(void) {
    Handle server, client;
    if (R_FAILED(svcCreateSession(&server, &client, 0, 0))) diagAbortWithResult(MAKERESULT(Module_HomebrewLoader, 12));
    Thread t;
    static u8 stack[0x4000] __attribute__((aligned(0x1000)));   // стек потоку — свій, не з кучі
    Result rc = threadCreate(&t, receiveHandle, (void*)(uintptr_t)server, stack, sizeof stack, 0x2C, -2);
    if (R_SUCCEEDED(rc)) rc = threadStart(&t);
    if (R_FAILED(rc)) { logRc("thread", rc); diagAbortWithResult(MAKERESULT(Module_HomebrewLoader, 10)); }
    hipcMakeRequestInline(armGetTls(), .num_copy_handles = 1).copy_handles[0] = CUR_PROCESS_HANDLE;
    svcSendSyncRequest(client);
    svcCloseHandle(client);
    threadWaitForExit(&t);
    threadClose(&t);
}

// ---------- завантаження ----------
static size_t rwSize(const NroHeader* h) { return (h->segments[2].size + h->bss_size + 0xFFF) & ~(size_t)0xFFF; }

static void unloadCurrent(void) {
    if (!g_nroSize) return;
    const NroHeader* h = &g_hdr;
    const u64 heap = (u64)g_heap;
    if (R_FAILED(svcUnmapProcessCodeMemory(g_proc, g_nroAddr + h->segments[0].file_off, heap + h->segments[0].file_off, h->segments[0].size)) ||
        R_FAILED(svcUnmapProcessCodeMemory(g_proc, g_nroAddr + h->segments[1].file_off, heap + h->segments[1].file_off, h->segments[1].size)) ||
        R_FAILED(svcUnmapProcessCodeMemory(g_proc, g_nroAddr + h->segments[2].file_off, heap + h->segments[2].file_off, rwSize(h))))
        diagAbortWithResult(MAKERESULT(Module_HomebrewLoader, 24));
    g_nroAddr = g_nroSize = 0;
}

// Прочитати .nro у кучу. false — файла немає або він зіпсований (тоді не падаємо, а повертаємось).
static bool readNro(const char* path) {
    if (R_FAILED(fsdevMountSdmc())) return false;
    bool ok = false;
    u8* buf = (u8*)g_heap;
    NroHeader* h = (NroHeader*)(buf + sizeof(NroStart));
    int fd = open(path, O_RDONLY);
    if (fd >= 0) {
        if (read(fd, buf, sizeof(NroStart) + sizeof(NroHeader)) == (ssize_t)(sizeof(NroStart) + sizeof(NroHeader)) &&
            buf[3] != 0xea && h->magic == NROHEADER_MAGIC && h->size > sizeof(NroStart) + sizeof(NroHeader) &&
            (u64)h->size + h->bss_size + 0x200000 < g_heapSize) {
            size_t rest = h->size - (sizeof(NroStart) + sizeof(NroHeader));
            ok = read(fd, buf + sizeof(NroStart) + sizeof(NroHeader), rest) == (ssize_t)rest;
            for (int i = 0; ok && i < 3; i++)
                if (h->segments[i].file_off >= h->size || h->segments[i].size > h->size ||
                    h->segments[i].file_off + h->segments[i].size > h->size) ok = false;
        }
        close(fd);
    }
    fsdevUnmountAll();
    if (ok) memcpy(&g_hdr, h, sizeof g_hdr);
    return ok;
}

static void NX_NORETURN run(const char* path, const char* argv) {
    memcpy((u8*)armGetTls() + 0x100, g_savedTls, sizeof g_savedTls);   // програма могла змінити TLS
    unloadCurrent();

    if (path != g_curPath) strcpy(g_curPath, path);
    if (argv != g_argv) { strncpy(g_argv, argv, sizeof g_argv - 1); g_argv[sizeof g_argv - 1] = 0; }
    heapFor(g_curPath);
    if (!readNro(g_curPath)) {
        logLine("cannot read", g_curPath, 0);
        if (strcmp(g_curPath, g_firstPath) != 0) run(g_firstPath, g_firstArgv);   // дочірня не вантажиться — назад до першої
        finish();
    }
    const NroHeader* h = &g_hdr;
    const size_t total = (h->size + h->bss_size + 0xFFF) & ~(size_t)0xFFF, rw = rwSize(h);

    virtmemLock();
    void* at = virtmemFindCodeMemory(total, 0);
    Result rc = svcMapProcessCodeMemory(g_proc, (u64)at, (u64)g_heap, total);
    virtmemUnlock();
    if (R_FAILED(rc)) fail(18);
    if (R_FAILED(svcSetProcessMemoryPermission(g_proc, (u64)at + h->segments[0].file_off, h->segments[0].size, Perm_Rx))) fail(19);
    if (R_FAILED(svcSetProcessMemoryPermission(g_proc, (u64)at + h->segments[1].file_off, h->segments[1].size, Perm_R))) fail(20);
    if (R_FAILED(svcSetProcessMemoryPermission(g_proc, (u64)at + h->segments[2].file_off, rw, Perm_Rw))) fail(21);

    const u64 nroSize = h->segments[2].file_off + rw;
    const u64 heapStart = (u64)g_heap + nroSize, heapSize = g_heapSize - nroSize;

    // Що програма дізнається від завантажувача (libnx читає це на старті замість звичайних системних даних).
    static ConfigEntry e[13];
    memset(e, 0, sizeof e);
    int n = 0;
    e[n++] = (ConfigEntry){ EntryType_MainThreadHandle, 0, { envGetMainThreadHandle(), 0 } };
    e[n++] = (ConfigEntry){ EntryType_ProcessHandle, 0, { g_proc, 0 } };
    e[n++] = (ConfigEntry){ EntryType_AppletType, 0, { g_app ? AppletType_Application : AppletType_LibraryApplet, 0 } };
    e[n++] = (ConfigEntry){ EntryType_OverrideHeap, EntryFlag_IsMandatory, { heapStart, heapSize } };
    e[n++] = (ConfigEntry){ EntryType_Argv, 0, { 0, (u64)(uintptr_t)g_argv } };
    e[n++] = (ConfigEntry){ EntryType_NextLoadPath, 0, { (u64)(uintptr_t)g_nextPath, (u64)(uintptr_t)g_nextArgv } };
    e[n++] = (ConfigEntry){ EntryType_LastLoadResult, 0, { g_lastRet, 0 } };
    ConfigEntry* sys1 = &e[n];
    e[n++] = (ConfigEntry){ EntryType_SyscallAvailableHint, 0, { UINT64_MAX, UINT64_MAX } };
    e[n++] = (ConfigEntry){ EntryType_SyscallAvailableHint2, 0, { UINT64_MAX, 0 } };
    e[n++] = (ConfigEntry){ EntryType_RandomSeed, 0, { randomGet64(), randomGet64() } };
    e[n++] = (ConfigEntry){ EntryType_UserIdStorage, 0, { (u64)(uintptr_t)&g_userIdStorage, 0 } };
    e[n++] = (ConfigEntry){ EntryType_HosVersion, 0, { hosversionGet(), hosversionIsAtmosphere() ? 0x41544d4f53504852ULL : 0 } };
    e[n++] = (ConfigEntry){ EntryType_EndOfList, 0, { (u64)(uintptr_t)g_notice, sizeof g_notice } };
    if (!g_sameProcessCodeMemory) {                // без Mesosphère ці виклики в межах процесу не працюють — не обіцяємо їх
        sys1->Value[0x4B / 64] &= ~(1ULL << (0x4B % 64));
        sys1->Value[0x4C / 64] &= ~(1ULL << (0x4C % 64));
    }

    g_nroAddr = (u64)at;
    g_nroSize = nroSize;
    // Only the independent application reaches this point after mapping a valid NRO.
    if (g_app && R_SUCCEEDED(fsdevMountSdmc())) {
        int fd = open("sdmc:/config/onyxshell/forward.ready", O_WRONLY|O_CREAT|O_EXCL, 0600);
        if (fd >= 0) close(fd);
        fsdevUnmountAll();
    }
    onyxEnter(e, (u64)-1, g_nroAddr);
}

// Програма повернулась (виклик з entry.s): що запускати далі.
void NX_NORETURN onyxNext(void) {
    if (g_nextPath[0]) {                           // програма попросила наступну (envSetNextLoad)
        static char p[512], a[2048];
        memcpy(p, g_nextPath, sizeof p); memcpy(a, g_nextArgv, sizeof a);
        g_nextPath[0] = 0; g_nextArgv[0] = 0;
        if (!a[0]) strcpy(a, p);
        run(p, a);
    }
    if (strcmp(g_curPath, g_firstPath) != 0) run(g_firstPath, g_firstArgv);   // дочірня закрилась — назад до першої
    unloadCurrent();
    finish();                                      // закрилась перша — повертаємось у onyxshell
}

int main(int argc, char** argv) {
    memcpy(g_savedTls, (u8*)armGetTls() + 0x100, sizeof g_savedTls);
    u64 pid = 0;
    svcGetInfo(&pid, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0);
    g_app = pid != 0x0100000000001009ULL;           // не слот редактора Mii — значить, нас запустили як гру
    if ((g_app || !requestFromArgs(argc, argv)) && !readRequest() && !(g_app && requestReturn()))
        finish();                                  // нас відкрила не onyxshell (наприклад, гра просить редактор Mii)
    smExit();                                      // далі служби відкриває сама програма
    g_sameProcessCodeMemory = detectMesosphere();
    setupHeap();
    getOwnProcessHandle();
    run(g_firstPath, g_firstArgv);
    return 0;
}
