// onyxcore — ядро onyxshell. Стоїть на місці HOME-меню (qlaunch, системний аплет) і нічого не малює.
//
// Інтерфейс (onyxshell.nro) працює окремим системним вікном: ядро відкриває «редактор Mii», на місці якого стоїть onyxloader,
// і той запускає інтерфейс. Ядро тримає те, що може лише HOME-меню: кнопки HOME і живлення, сон, ігри, Альбом.
// Повідомлення системи ядро пересилає інтерфейсу, команди інтерфейсу виконує (формат — source/homeipc.hpp).
//
// Альбом відкривається, лише коли інтерфейс закрився: тоді на екрані немає нічого нашого, і Альбом отримує екран,
// як під стандартним меню. Після Альбому ядро знову запускає інтерфейс.

#include "../../source/homeswitch.h"
#include <switch.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <unistd.h>
#include <sys/stat.h>
#include "homeipc.hpp"
#include <vector>
#include <string>

using namespace homeipc;

extern "C" {
u32 __nx_applet_type = AppletType_SystemApplet;
u32 __nx_fs_num_sessions = 2;

// Ядру потрібно кілька мегабайт; решту спільної пам'яті отримують інтерфейс і системні вікна.
extern char* fake_heap_start;
extern char* fake_heap_end;
void __libnx_initheap(void) {
    static char heap[6 << 20];
    fake_heap_start = heap;
    fake_heap_end = heap + sizeof heap;
}

// Лише потрібні служби. Стандартний старт libnx відкриває ще й службу часу (і hid): з'єднань у неї мало,
// і без вільного Kefir Hub у режимі гри падав на старті (2345-0038, InitFail_Time).
void __appInit(void) {
    if (R_FAILED(smInitialize())) diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_SM));
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysFirmwareVersion fw;
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw)))
            hosversionSet((detectMesosphere() ? BIT(31) : 0) | MAKEHOSVERSION(fw.major, fw.minor, fw.micro));
        setsysExit();
    }
    if (R_FAILED(appletInitialize())) diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_AM));
    if (R_FAILED(fsInitialize())) diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_FS));
    fsdevMountSdmc();
}
void __appExit(void) {
    fsdevUnmountAll();
    fsExit();
    appletExit();
    smExit();
}
}

static const char* kLog = "sdmc:/config/onyxshell/shell.log";
static const char* kGuard = "sdmc:/config/onyxshell/boot_guard";

static void log(const char* fmt, ...) {
    FILE* f = fopen(kLog, "a");
    if (!f) return;
    fprintf(f, "[%8lu] core: ", (unsigned long)(armTicksToNs(armGetSystemTick()) / 1000000ULL));
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static double nowSec() { return double(armTicksToNs(armGetSystemTick()) / 1000000ULL) / 1000.0; }

// ---------- запобіжник: HOME-меню не може завершитися, а збій на старті не має зациклити консоль ----------
[[noreturn]] static void fallBackToStockMenu(const char* why) {
    log("FALLBACK to stock HOME menu: %s", why);
    homeswSet(0);                                          // разом з меню — і наш оверлей та onyxloader (стандартна система цілком)
    if (FILE* f = fopen(kGuard, "w")) { fputs("0", f); fclose(f); }
    if (R_SUCCEEDED(bpcInitialize())) bpcRebootSystem();
    for (;;) svcSleepThread(1000000000ULL);
}

static void bootGuard() {
    int n = 0;
    if (FILE* f = fopen(kGuard, "r")) { if (fscanf(f, "%d", &n) != 1) n = 0; fclose(f); }
    if (n >= 2) fallBackToStockMenu("two failed starts in a row");
    if (FILE* f = fopen(kGuard, "w")) { fprintf(f, "%d", n + 1); fclose(f); }
}

// Чи зареєстрована служба (Atmosphère: sm 65100 AtmosphereHasService). Звичайний smGetService на службу, якої немає,
// не повертає помилку, а чекає, поки вона з'явиться, — вічно (наприклад, служб onyxoverlay, коли стоїть стандартний оверлей).
static bool serviceExists(const char* name) {
    u8 has = 0;
    const SmServiceName n = smEncodeName(name);
    return R_SUCCEEDED((hosversionAtLeast(12, 0, 0) ? tipcDispatchInOut(smGetServiceSessionTipc(), 65100, n, has)   /* з fw 12 sm говорить TIPC */ : serviceDispatchInOut(smGetServiceSession(), 65100, n, has))) && has;
}

// ---------- гра ----------
static AppletApplication g_app;
static bool g_hasApp = false;
static u64 g_appId = 0;

// Як стандартне меню (і uLaunch): перед запуском переконатися, що в гри є всі збереження, які вона оголосила в NACP.
// Сама гра їх створити не може; без них вона може тихо закритися ще на старті (так поводилась Зельда).
static void ensureSave(u64 app, u64 owner, AccountUid uid, FsSaveDataType type, FsSaveDataSpaceId space, u64 size, u64 journal) {
    if (!size) return;
    FsSaveDataAttribute attr{};
    attr.application_id = app; attr.uid = uid; attr.save_data_type = type; attr.save_data_rank = FsSaveDataRank_Primary;
    FsFileSystem fs;
    if (R_SUCCEEDED(fsOpenSaveDataFileSystem(&fs, space, &attr))) { fsFsClose(&fs); return; }   // уже є
    FsSaveDataCreationInfo info{};
    info.save_data_size = s64(size); info.journal_size = s64(journal); info.available_size = 0x4000;
    info.owner_id = owner; info.save_data_space_id = u8(space);
    FsSaveDataMetaInfo meta{};
    if (type != FsSaveDataType_Bcat) { meta.size = 0x40060; meta.type = FsSaveDataMetaType_Thumbnail; }
    Result rc = fsCreateSaveDataFileSystem(&attr, &info, &meta);
    log("save data type %d for %016lX: created 0x%X (%lu KB)", int(type), (unsigned long)app, rc, (unsigned long)(size >> 10));
}

static void prepareGame(u64 id, AccountUid uid) {
    if (R_FAILED(nsInitialize())) return;
    Result t = nsTouchApplication(id);
    auto* d = (NsApplicationControlData*)malloc(sizeof(NsApplicationControlData));
    u64 sz = 0;
    Result rc = d ? nsGetApplicationControlData(NsApplicationControlSource_Storage, id, d, sizeof *d, &sz) : -1;
    nsExit();
    log("prepare %016lX: touch 0x%X, control 0x%X", (unsigned long)id, t, rc);
    if (R_SUCCEEDED(rc)) {
        const NacpStruct& n = d->nacp;
        if (accountUidIsValid(&uid))
            ensureSave(id, n.save_data_owner_id, uid, FsSaveDataType_Account, FsSaveDataSpaceId_User, n.user_account_save_data_size, n.user_account_save_data_journal_size);
        ensureSave(id, n.save_data_owner_id, {}, FsSaveDataType_Device, FsSaveDataSpaceId_User, n.device_save_data_size, n.device_save_data_journal_size);
        ensureSave(id, n.save_data_owner_id, {}, FsSaveDataType_Temporary, FsSaveDataSpaceId_Temporary, n.temporary_storage_size, 0);
        ensureSave(id, n.save_data_owner_id, {}, FsSaveDataType_Cache, FsSaveDataSpaceId_User, n.cache_storage_size, n.cache_storage_journal_size);
        ensureSave(id, 0x010000000000000CULL, {}, FsSaveDataType_Bcat, FsSaveDataSpaceId_User, n.bcat_delivery_cache_storage_size, 0x200000);
    }
    free(d);
}

static int startGame(u64 id, AccountUid uid) {
    prepareGame(id, uid);
    Result rc = appletCreateApplication(&g_app, id);
    log("create app %016lX: 0x%X", id, rc);
    if (R_FAILED(rc)) return -int(0x1000000 | R_VALUE(rc));
    {   // Як стандартне HOME-меню: сказати системі, які профілі грають (від цього залежать права на цифрові ігри).
        // Вибраний профіль — якщо гра його просила; інакше — усі профілі консолі.
        AccountUid uids[ACC_USER_LIST_SIZE] = {};
        s32 n = 0;
        if (accountUidIsValid(&uid)) { uids[0] = uid; n = 1; }
        else if (R_SUCCEEDED(accountInitialize(AccountServiceType_System))) { accountListAllUsers(uids, ACC_USER_LIST_SIZE, &n); accountExit(); }
        rc = appletApplicationSetUsers(&g_app, uids, n, false);
        log("set users (%d): 0x%X", int(n), rc);
    }
    if (accountUidIsValid(&uid)) {   // параметр запуску PreselectedUser (як читає accountGetPreselectedUser у libnx)
        struct { u32 magic; u8 selected; u8 pad[3]; AccountUid uid; u8 unk[0x70]; } pu{};
        pu.magic = 0xC79497CA; pu.selected = 1; pu.uid = uid;
        AppletStorage st;
        if (R_SUCCEEDED(appletCreateStorage(&st, sizeof pu))) {
            appletStorageWrite(&st, 0, &pu, sizeof pu);
            rc = appletApplicationPushLaunchParameter(&g_app, AppletLaunchParameterKind_PreselectedUser, &st);
            log("push preselected user: 0x%X", rc);
        }
    }
    {   // Як стандартне меню: права на гру (цифрові ігри перевіряють права власника). Емулятор Lichii реалізує обидві команди —
        // справжнє меню їх кличе; що саме вони вмикають у системі, достеменно не відомо, тому все — у журнал.
        bool avail = false; u64 rh = 0;
        Result r1 = appletApplicationCheckRightsEnvironmentAvailable(&g_app, &avail);
        Result r2 = appletApplicationGetNsRightsEnvironmentHandle(&g_app, &rh);
        log("rights: available %d (0x%X), environment %016lX (0x%X)", int(avail), r1, (unsigned long)rh, r2);
    }
    appletUnlockForeground();
    rc = appletApplicationStart(&g_app);
    log("start: 0x%X", rc);
    if (R_FAILED(rc)) { appletApplicationClose(&g_app); return -int(0x2000000 | R_VALUE(rc)); }
    g_hasApp = true; g_appId = id;
    // екран запуску гри малює onyxoverlay сам — за повідомленням системи 55 (ShowApplicationLogo), як стоковий оверлей
    rc = appletApplicationRequestForApplicationToGetForeground(&g_app);
    log("to foreground: 0x%X", rc);
    return 1;
}

static void closeGame() {
    if (!g_hasApp) return;
    appletApplicationTerminateAllLibraryApplets(&g_app);
    Result rc = appletApplicationRequestExit(&g_app);
    log("request exit: 0x%X", rc);
    for (int i = 0; i < 150 && !appletApplicationCheckFinished(&g_app); i++) svcSleepThread(20000000ULL);   // до 3 с
    if (!appletApplicationCheckFinished(&g_app)) { rc = appletApplicationTerminate(&g_app); log("terminate: 0x%X", rc); }
    appletApplicationClose(&g_app);
    g_hasApp = false; g_appId = 0;
}

// ---------- вікна: інтерфейс і Альбом ----------
static AppletId g_windowId = AppletId_LibraryAppletPhotoViewer;
static AppletHolder g_ui, g_window;
static bool g_uiOpen = false, g_uiReady = false, g_windowOpen = false, g_windowPending = false;
static double g_uiStartedAt = 0, g_uiExitAskedAt = -1;
static int g_uiQuickFails = 0;
static bool g_bootMarked = false;
static double g_readyAt = -1;
static const char* kWantAlbum = "sdmc:/config/onyxshell/want_album";

static void send(const Msg& m) {
    if (!g_uiOpen) return;
    AppletStorage st;
    if (R_FAILED(appletCreateStorage(&st, sizeof m))) return;
    appletStorageWrite(&st, 0, &m, sizeof m);
    Result rc = appletHolderPushInteractiveInData(&g_ui, &st);   // libnx закриває сховище сам
    if (R_FAILED(rc)) log("send kind %u: 0x%X", m.kind, rc);
}
static void sendEvent(u64 ev) { Msg m; m.kind = AmEvent; m.a = ev; send(m); }
static void reply(u64 v) { Msg m; m.kind = Reply; m.a = v; send(m); }

// ---------- onyxloader без постійної підміни редактора Mii ----------
// Atmosphère дозволяє на мить віддати системі код для програми («зовнішній код», ldr:shel 65000 / 65001).
// Ядро реєструє onyxloader для слоту редактора Mii лише на час створення вікна інтерфейсу і саме роздає його файли
// (з config/onyxshell/onyxloader.nsp). Решту часу редактор Mii — справжній. Що запускати, onyxloader отримує
// як аргументи програми (ldr:shel SetProgramArguments), без файла-запиту.
// Системний завантажувач у такої файлової системи лише відкриває файли й читає їх: обслуговуємо OpenFile, Read, GetSize.
// Слот Альбому — як у uLaunch, OmniLaunch і SwitchU. Справжній Альбом від цього не страждає: система сама прибирає
// зареєстрований код одразу після створення процесу, тож наступне відкриття Альбому — справжнє.
static constexpr u64 kUiSlot = 0x010000000000100DULL;
static volatile bool g_ecsServed = false;   // система справді взяла файли з нашого сервера
static bool g_ecsBroken = false;            // ні — до кінця сесії запускаємо по-старому (onyxloader у слоті редактора Mii)
static const char* kLoaderNsp = "sdmc:/config/onyxshell/onyxloader.nsp";
struct EcsFile { std::string name; u64 off, size; };
static std::vector<u8> g_nsp;
static std::vector<EcsFile> g_nspFiles;
static Thread g_ecsThread;
static bool g_ecsThreadOn = false, g_ldrOk = false;
static Handle g_ecsServer = INVALID_HANDLE;
alignas(16) static u8 g_ecsPtrBuf[0x400];

static bool loadLoaderNsp() {
    g_nsp.clear(); g_nspFiles.clear();
    FILE* f = fopen(kLoaderNsp, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END); const long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz > 0x10 && sz < (4 << 20)) { g_nsp.resize(sz); if (fread(g_nsp.data(), 1, sz, f) != size_t(sz)) g_nsp.clear(); }
    fclose(f);
    if (g_nsp.size() < 0x10 || memcmp(g_nsp.data(), "PFS0", 4) != 0) { g_nsp.clear(); return false; }
    u32 n, strSize; memcpy(&n, &g_nsp[4], 4); memcpy(&strSize, &g_nsp[8], 4);
    const u64 table = 0x10, strs = table + u64(n) * 0x18, data = strs + strSize;
    if (data > g_nsp.size()) { g_nsp.clear(); return false; }
    for (u32 i = 0; i < n; i++) {
        u64 off, size; u32 nameOff;
        memcpy(&off, &g_nsp[table + i * 0x18], 8); memcpy(&size, &g_nsp[table + i * 0x18 + 8], 8); memcpy(&nameOff, &g_nsp[table + i * 0x18 + 16], 4);
        if (nameOff >= strSize || data + off + size > g_nsp.size()) continue;
        g_nspFiles.push_back({ std::string((const char*)&g_nsp[strs + nameOff]), data + off, size });
    }
    return !g_nspFiles.empty();
}

static void ecsServe(void*) {
    Handle hs[8]; int kind[8];                      // 0 — файлова система, k > 0 — відкритий файл g_nspFiles[k - 1]
    int n = 1; hs[0] = g_ecsServer; kind[0] = 0;
    auto drop = [&](int i) { svcCloseHandle(hs[i]); hs[i] = hs[n - 1]; kind[i] = kind[n - 1]; n--; };
    while (n > 0) {
        void* tls = armGetTls();
        HipcRequest rq = hipcMakeRequest(tls, (HipcMetadata){ .num_recv_statics = HIPC_AUTO_RECV_STATIC });
        rq.recv_list[0] = hipcMakeRecvStatic(g_ecsPtrBuf, sizeof g_ecsPtrBuf);
        s32 idx = -1;
        Result rc = svcReplyAndReceive(&idx, hs, n, INVALID_HANDLE, UINT64_MAX);
        if (rc == 0xF601) { log("loader code: session %d closed by client", idx); if (idx >= 0 && idx < n) drop(idx); continue; }        // клієнт закрив сесію
        if (R_FAILED(rc) || idx < 0 || idx >= n) { log("loader code: receive 0x%X", rc); break; }
        const HipcParsedRequest p = hipcParseRequest(tls);
        log("loader code: msg type %u on %d (kind %d), statics %u, recv bufs %u", p.meta.type, idx, kind[idx], p.meta.num_send_statics, p.meta.num_recv_buffers);
        if (p.meta.type == CmifCommandType_Close) { drop(idx); continue; }
        const CmifInHeader* ih = (const CmifInHeader*)cmifGetAlignedDataStart(p.data.data_words, tls);
        const u8* raw = (const u8*)(ih + 1);
        Result res = 0; u8 out[8] = {}; u32 outSize = 0; Handle moveH = INVALID_HANDLE;
        if (p.meta.type == CmifCommandType_Control || p.meta.type == CmifCommandType_ControlWithContext) {
            if (ih->command_id == 3) { const u16 sz = sizeof g_ecsPtrBuf; memcpy(out, &sz, 2); outSize = 2; }    // QueryPointerBufferSize
            else res = MAKERESULT(Module_Libnx, LibnxError_BadInput);
        } else if (kind[idx] == 0) {                 // IFileSystem
            if (ih->command_id == 8 && p.meta.num_send_statics > 0) {   // OpenFile(mode, path)
                char path[0x302] = {};
                const size_t plen = hipcGetStaticSize(&p.data.send_statics[0]);
                memcpy(path, hipcGetStaticAddress(&p.data.send_statics[0]), plen < sizeof path - 1 ? plen : sizeof path - 1);
                const char* name = path[0] == '/' ? path + 1 : path;
                int found = -1;
                for (size_t i = 0; i < g_nspFiles.size(); i++) if (g_nspFiles[i].name == name) found = int(i);
                if (found >= 0 && n < 8) {
                    g_ecsServed = true;
                    Handle srv, cli;
                    if (R_SUCCEEDED(svcCreateSession(&srv, &cli, false, 0))) { hs[n] = srv; kind[n] = found + 1; n++; moveH = cli; }
                    else res = MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
                } else res = MAKERESULT(2, 1);           // fs: PathNotFound — так завантажувач дізнається, що rtld/sdk/subsdk немає
                log("loader code: open %s -> %s", path, found >= 0 ? "ok" : "none");
            } else res = MAKERESULT(2, 6000);
        } else {                                     // IFile
            const EcsFile& f = g_nspFiles[kind[idx] - 1];
            if (ih->command_id == 0 && p.meta.num_recv_buffers > 0) {   // Read(option, offset, size)
                s64 off = 0, size = 0; memcpy(&off, raw + 8, 8); memcpy(&size, raw + 16, 8);
                const size_t cap = hipcGetBufferSize(&p.data.recv_buffers[0]);
                u64 done = 0;
                if (off >= 0 && u64(off) < f.size) {
                    done = f.size - u64(off);
                    if (done > u64(size)) done = u64(size);
                    if (done > cap) done = cap;
                    memcpy(hipcGetBufferAddress(&p.data.recv_buffers[0]), &g_nsp[f.off + u64(off)], done);
                }
                memcpy(out, &done, 8); outSize = 8;
            } else if (ih->command_id == 4) { const s64 sz = s64(f.size); memcpy(out, &sz, 8); outSize = 8; }   // GetSize
            else res = MAKERESULT(2, 6000);
        }
        HipcRequest r = hipcMakeRequest(tls, (HipcMetadata){ .num_data_words = 12, .num_move_handles = moveH != INVALID_HANDLE ? 1u : 0u });
        CmifOutHeader* oh = (CmifOutHeader*)cmifGetAlignedDataStart(r.data_words, tls);
        oh->magic = CMIF_OUT_HEADER_MAGIC; oh->version = 0; oh->result = res; oh->token = 0;
        memcpy(oh + 1, out, outSize);
        if (moveH != INVALID_HANDLE) r.move_handles[0] = moveH;
        const Handle to = hs[idx];
        Result rr = svcReplyAndReceive(&idx, nullptr, 0, to, 0);   // лише відповідь (тайм-аут прийому тут очікуваний)
        log("loader code: cmd %u -> 0x%X, reply 0x%X", ih->command_id, res, rr);
    }
    log("loader code: server done");
}

// Перед створенням вікна інтерфейсу: віддати onyxloader системі й передати, що йому запускати.
static bool loaderBegin(const char* nro) {
    if (!g_ldrOk) g_ldrOk = R_SUCCEEDED(ldrShellInitialize());
    if (!g_ldrOk || (g_nsp.empty() && !loadLoaderNsp())) { log("loader code: not available (ldr %d, nsp %d)", int(g_ldrOk), int(!g_nsp.empty())); return false; }
    if (g_ecsThreadOn) { threadWaitForExit(&g_ecsThread); threadClose(&g_ecsThread); g_ecsThreadOn = false; }
    char args[600];
    snprintf(args, sizeof args, strchr(nro, ' ') ? "onyxloader \"%s\"" : "onyxloader %s", nro);
    Result rc = ldrShellSetProgramArguments(kUiSlot, args, strlen(args) + 1);
    if (R_FAILED(rc)) { log("loader code: arguments 0x%X", rc); return false; }
    g_ecsServer = INVALID_HANDLE;
    rc = serviceDispatchIn(ldrShellGetServiceSession(), 65000, kUiSlot, .out_handle_attrs = { SfOutHandleAttr_HipcMove }, .out_handles = &g_ecsServer);
    if (R_FAILED(rc)) { log("loader code: register 0x%X", rc); return false; }
    log("loader code: registered, server handle 0x%X, %d files in nsp", g_ecsServer, int(g_nspFiles.size()));
    rc = threadCreate(&g_ecsThread, ecsServe, nullptr, nullptr, 0x8000, 0x2C, -2);
    if (R_SUCCEEDED(rc)) rc = threadStart(&g_ecsThread);
    if (R_FAILED(rc)) { log("loader code: thread 0x%X", rc); serviceDispatchIn(ldrShellGetServiceSession(), 65001, kUiSlot); svcCloseHandle(g_ecsServer); return false; }
    g_ecsThreadOn = true;
    return true;
}

// Після старту вікна: прибрати свій код і аргументи — наступне відкриття редактора Mii (наприклад, грою) буде справжнім.
static void loaderEnd() {
    Result rc = serviceDispatchIn(ldrShellGetServiceSession(), 65001, kUiSlot);
    const char none[1] = { 0 };
    ldrShellSetProgramArguments(kUiSlot, none, sizeof none);
    log("loader code: unregistered 0x%X", rc);
}

static constexpr char uiBackup[] = "sdmc:/config/onyxshell/onyxshell.nro.previous";
static bool uiTrial = false;

static void applyUiUpdate() {
    constexpr char staged[] = "sdmc:/config/onyxshell/onyxshell.nro.new";
    if (access(UI_NRO,F_OK) != 0 && access(uiBackup,F_OK) == 0)
        rename(uiBackup,UI_NRO);
    if (access(staged,F_OK) != 0 || uiTrial) return;
    const bool existing = access(UI_NRO,F_OK) == 0;
    if (existing) {
        remove(uiBackup);
        if (rename(UI_NRO,uiBackup) != 0) { log("ui: backup failed"); return; }
    }
    int r = rename(staged,UI_NRO);
    if (r && existing) rename(uiBackup,UI_NRO);
    uiTrial = !r && existing;
    log("ui: new version applied: %d", r);
}

static bool launchUi(u64 flags) {
    remove(kWantAlbum);
    // Нова версія інтерфейсу: встановлювач кладе її поруч (поки інтерфейс працює, його файл відкритий і не замінюється)
    applyUiUpdate();
    if (access(UI_NRO, F_OK) != 0) fallBackToStockMenu("onyxshell.nro is missing");
    // onyxloader постійно в слоті редактора Mii (так на Kefir, де зареєстрований код не працює) — одразу через нього.
    // Зареєстрований код (слот Альбому) пробуємо лише без нього — на звичайному Atmosphère.
    static const bool staticLoader = access("sdmc:/atmosphere/contents/0100000000001009/exefs.nsp", F_OK) == 0;
    const bool ecs = !staticLoader && !g_ecsBroken && loaderBegin(UI_NRO);
    // Запасний шлях: onyxloader у слоті редактора Mii (якщо він там лежить) читає файл-запит.
    if (FILE* f = fopen("sdmc:/config/onyxshell/launch.txt", "w")) { fprintf(f, "%s\n%s\n", UI_NRO, UI_NRO); fclose(f); }
    g_ecsServed = false;
    Result rc = appletCreateLibraryApplet(&g_ui, ecs ? AppletId_LibraryAppletPhotoViewer : AppletId_LibraryAppletMiiEdit, LibAppletMode_AllForeground);
    if (R_FAILED(rc) && ecs) loaderEnd();
    log("ui: create 0x%X in %s slot (flags %lu)", rc, ecs ? "album" : "mii editor", (unsigned long)flags);
    if (R_FAILED(rc)) return false;
    LibAppletArgs args;
    libappletArgsCreate(&args, ecs ? 0x10000 : 0);
    libappletArgsPush(&args, &g_ui);
    AppletStorage st;
    if (ecs) {   // якщо система все ж запустить справжній Альбом — хай отримає свої правильні дані і просто відкриється, а не впаде
        const u8 mode = AlbumLaArg_ShowAllAlbumFilesForHomeMenu;
        if (R_SUCCEEDED(appletCreateStorage(&st, 1))) { appletStorageWrite(&st, 0, &mode, 1); appletHolderPushInData(&g_ui, &st); }
    }
    Msg init; init.kind = Init; init.a = g_hasApp ? g_appId : 0; init.b = flags;
    if (R_SUCCEEDED(appletCreateStorage(&st, sizeof init))) { appletStorageWrite(&st, 0, &init, sizeof init); appletHolderPushInData(&g_ui, &st); }
    rc = appletHolderStart(&g_ui);
    log("ui: start 0x%X", rc);
    if (ecs) {
        loaderEnd();
        if (!g_ecsServed) {   // система обійшла наш код: це справжній Альбом — закриваємо й запускаємо по-старому
            log("loader code: system did not use it -> fallback to the mii editor slot for this session");
            g_ecsBroken = true;
            if (R_SUCCEEDED(rc)) appletHolderRequestExitOrTerminate(&g_ui, 3000000000ULL);
            appletHolderClose(&g_ui);
            return launchUi(flags);
        }
        remove("sdmc:/config/onyxshell/launch.txt");   // спрацювало: файл-запит не потрібен (інакше страховочний onyxloader відкрив би інтерфейс замість редактора Mii для гри)
    }
    if (R_FAILED(rc)) { appletHolderClose(&g_ui); return false; }
    g_uiOpen = true; g_uiReady = false; g_uiStartedAt = nowSec(); g_uiExitAskedAt = -1;
    return true;
}

// Альбом і налаштування мережі використовують один слот після виходу інтерфейсу.
static void openSystemWindow() {
    const bool net = g_windowId == AppletId_LibraryAppletNetConnect;
    const char* name = net ? "netConnect" : "album";
    Result rc = appletCreateLibraryApplet(&g_window, g_windowId, LibAppletMode_AllForeground);
    log("%s: create 0x%X", name, rc);
    if (R_SUCCEEDED(rc)) {
        LibAppletArgs args;
        libappletArgsCreate(&args, net ? 1 : 0x10000);
        libappletArgsSetPlayStartupSound(&args, true);
        rc = libappletArgsPush(&args, &g_window);
        if (R_SUCCEEDED(rc)) {
            if (net) {
                const u32 homeMenuMode = 1; // повний список мереж, навіть за активного з'єднання
                rc = libappletPushInData(&g_window, &homeMenuMode, sizeof homeMenuMode);
            } else {
                const u8 mode = AlbumLaArg_ShowAllAlbumFilesForHomeMenu;
                rc = libappletPushInData(&g_window, &mode, sizeof mode);
            }
        }
        if (R_SUCCEEDED(rc)) rc = appletHolderStart(&g_window);
        log("%s: start 0x%X", name, rc);
        if (R_SUCCEEDED(rc)) { g_windowOpen = true; return; }
        appletHolderClose(&g_window);
    }
    launchUi(net ? (FlagAfterNetwork | FlagNetworkError) : FlagAfterAlbum);
}

// ---------- кнопка HOME ----------
static ::Event g_homeEv;
static bool g_homeOk = false;
static double g_homeAt = -10;

static void onHome() {
    if (nowSec() - g_homeAt < .4f) return;                     // те саме натискання прийшло іншим шляхом
    g_homeAt = nowSec();
    if (g_windowOpen) { Result rc = appletHolderRequestExit(&g_window); log("HOME: close system applet 0x%X", rc); return; }
    if (g_uiOpen && !g_uiReady) {                               // у вікні зараз hbmenu чи інша .nro — закрити її, onyxloader поверне інтерфейс
        Result rc = appletHolderRequestExit(&g_ui); g_uiExitAskedAt = nowSec();
        log("HOME: close homebrew 0x%X", rc);
        return;
    }
    sendEvent(20);
}

// ---------- команди від onyxoverlay (панель керування): підключення до служби — і є команда ----------
enum OvCmd { OvSleep, OvSettings, OvPads, OvOff, OvReboot, OvCount };
static Handle g_ovPort[OvCount];
static double g_powerDeadline = -1;
static bool g_powerOff = false;

static void ovInit() {
    const char* names[OvCount] = { "onyx:slp", "onyx:set", "onyx:pad", "onyx:off", "onyx:rbt" };
    for (int i = 0; i < OvCount; i++) {
        g_ovPort[i] = INVALID_HANDLE;
        Result rc = smRegisterService(&g_ovPort[i], smEncodeName(names[i]), false, 2);
        if (R_FAILED(rc)) { g_ovPort[i] = INVALID_HANDLE; log("overlay port %s: 0x%X", names[i], rc); }
    }
}

static void ovPoll() {
    if (g_powerDeadline >= 0 && nowSec() >= g_powerDeadline) {
        g_powerDeadline = -1;
        log("power fallback -> %s", g_powerOff ? "shutdown" : "reboot");
        if (R_SUCCEEDED(bpcInitialize())) { if (g_powerOff) bpcShutdownSystem(); else bpcRebootSystem(); }
    }
    for (int i = 0; i < OvCount; i++) {
        if (g_ovPort[i] == INVALID_HANDLE || R_FAILED(svcWaitSynchronizationSingle(g_ovPort[i], 0))) continue;
        Handle sess;
        if (R_SUCCEEDED(svcAcceptSession(&sess, g_ovPort[i]))) svcCloseHandle(sess);
        log("overlay command %d", i);
        switch (i) {
        case OvSleep: { Result rc = appletStartSleepSequence(true); log("sleep: 0x%X", rc); break; }
        case OvOff: case OvReboot:
            // вимикає інтерфейс (зберегти налаштування, екран зі значком, перезавантаження в Hekate, якщо так налаштовано);
            // якщо інтерфейс завис і за 2,5 с не вимкнув сам — ядро гарантовано виконає дію напряму через bpc.
            g_powerOff = (i == OvOff);
            if (g_uiReady) { appletRequestToGetForeground(); sendEvent(g_powerOff ? 1005 : 1006); g_powerDeadline = nowSec() + 2.5; }
            else {                                               // інтерфейсу немає — системна послідовність, запасне — bpc
                Result rc = g_powerOff ? appletStartShutdownSequence() : appletStartRebootSequence();
                log("%s sequence (no ui): 0x%X", g_powerOff ? "shutdown" : "reboot", rc);
                if (R_SUCCEEDED(rc)) g_powerDeadline = nowSec() + 10;
                else if (R_SUCCEEDED(bpcInitialize())) { if (g_powerOff) bpcShutdownSystem(); else bpcRebootSystem(); }
            }
            break;
        case OvSettings: case OvPads:
            if (!g_uiReady) break;                               // інтерфейс зараз закритий (Альбом, hbmenu)
            sendEvent(i == OvSettings ? 1010 : 1012);
            { Result rc = appletRequestToGetForeground(); log("menu to foreground: 0x%X", rc); }
            break;
        }
    }
}

// Утримання HOME: панель керування (onyxoverlay) — одразу поверх того, що на екрані. Без служби — як раніше, через меню.
static double g_holdAt = -10;
static void onHomeHold() {
    if (nowSec() - g_holdAt < 1.f) return;                     // те саме утримання прийшло двома шляхами
    g_holdAt = nowSec();
    Service s;
    if (serviceExists("onyx:ov") && R_SUCCEEDED(smGetService(&s, "onyx:ov"))) { serviceClose(&s); log("HOME hold -> overlay"); }
    else sendEvent(21);
}

static void handleCommand(const Msg& m) {
    switch (m.kind) {
    case Ready:
        uiTrial = false;
        g_uiReady = true; g_uiQuickFails = 0;
        if (g_readyAt < 0) g_readyAt = nowSec();
        log("ui ready");
        break;
    case StartGame: {
        AccountUid uid{}; uid.uid[0] = m.b; uid.uid[1] = m.c;
        reply(u64(s64(startGame(m.a, uid))));
        break;
    }
    case ResumeGame:
        if (g_hasApp) { Result rc = appletApplicationRequestForApplicationToGetForeground(&g_app); log("resume: 0x%X", rc); }
        break;
    case CloseGame: closeGame(); reply(1); break;
    case MenuFront: { Result rc = appletRequestToGetForeground(); log("menu to foreground: 0x%X", rc); break; }
    case Sleep: { Result rc = appletStartSleepSequence(true); log("sleep: 0x%X", rc); break; }
    case OpenNetwork:
    case OpenAlbum:
        remove(kWantAlbum);
        g_windowId = m.kind == OpenNetwork ? AppletId_LibraryAppletNetConnect : AppletId_LibraryAppletPhotoViewer;
        g_windowPending = true;
        g_uiReady = false;
        g_uiExitAskedAt = nowSec();
        log("ui requests system applet %u", unsigned(g_windowId));
        break;
    case Leaving: g_uiReady = false; log("ui leaving (homebrew next)"); break;
    case Power: {
        // Як стандартне меню: система сама закриває програми й служби (і звук), а тоді вимикає живлення.
        // Пряме bpc — лише запасний шлях: різке скидання клацає динаміком.
        g_powerOff = m.a != 0;
        Result rc = g_powerOff ? appletStartShutdownSequence() : appletStartRebootSequence();
        log("%s sequence: 0x%X", g_powerOff ? "shutdown" : "reboot", rc);
        if (R_SUCCEEDED(rc)) { g_powerDeadline = nowSec() + 10; reply(1); }
        else { g_powerDeadline = -1; reply(0); }
        break;
    }
    default: log("unknown command %u", m.kind); break;
    }
}

static void pollUi() {
    if (!g_uiOpen) return;
    AppletStorage st;
    while (R_SUCCEEDED(appletHolderPopInteractiveOutData(&g_ui, &st))) {
        Msg m{}; s64 size = 0;
        appletStorageGetSize(&st, &size);
        if (size >= s64(sizeof m)) appletStorageRead(&st, 0, &m, sizeof m);
        appletStorageClose(&st);
        if (m.magic == MAGIC) handleCommand(m);
    }
    if (!g_windowPending && access(kWantAlbum, F_OK) == 0) {
        remove(kWantAlbum);
        g_windowId = AppletId_LibraryAppletPhotoViewer;
        g_windowPending = true; g_uiReady = false; g_uiExitAskedAt = nowSec();
        log("ui asks for album (flag)");
    }
    if (g_uiExitAskedAt >= 0 && nowSec() - g_uiExitAskedAt > (g_windowPending ? 3.0 : 6.0)) {   // вікно не закрилось по проханню
        log("%s did not exit, terminate", g_windowPending ? "ui (system applet)" : "homebrew");
        appletHolderTerminate(&g_ui); g_uiExitAskedAt = -1;
    }
    if (!appletHolderCheckFinished(&g_ui)) return;
    LibAppletExitReason why = appletHolderGetExitReason(&g_ui);
    appletHolderClose(&g_ui);
    g_uiOpen = false;
    const bool quick = !g_uiReady && !g_windowPending && nowSec() - g_uiStartedAt < 10;
    log("ui finished, reason %d%s", int(why), quick ? " (before ready)" : "");
    g_uiReady = false;
    if (g_windowPending) { g_windowPending = false; openSystemWindow(); return; }
    if (uiTrial && access(uiBackup,F_OK) == 0) {
        constexpr char failed[] = "sdmc:/config/onyxshell/onyxshell.nro.failed";
        remove(failed);
        if (rename(UI_NRO,failed) == 0) {
            if (rename(uiBackup,UI_NRO) != 0) rename(failed,UI_NRO);
            else log("ui: restored previous build after failure before Ready");
        }
        uiTrial = false;
    }
    if (quick && ++g_uiQuickFails >= 3) fallBackToStockMenu("interface fails to start");
    launchUi(0);
}

static void pollSystemWindow() {
    if (!g_windowOpen || !appletHolderCheckFinished(&g_window)) return;
    const auto reason = appletHolderGetExitReason(&g_window);
    log("system applet %u finished, reason %d", unsigned(g_windowId), int(reason));
    appletHolderClose(&g_window);
    g_windowOpen = false;
    u64 flags = FlagAfterAlbum;
    if (g_windowId == AppletId_LibraryAppletNetConnect) {
        flags = FlagAfterNetwork;
        if (reason == LibAppletExitReason_Abnormal || reason == LibAppletExitReason_Unexpected) flags |= FlagNetworkError;
    }
    launchUi(flags);
}

static int popGeneralChannel() {
    AppletStorage st;
    if (R_FAILED(appletPopFromGeneralChannel(&st))) return -1;
    u8 buf[0x10] = {}; s64 size = 0;
    appletStorageGetSize(&st, &size);
    appletStorageRead(&st, 0, buf, size < s64(sizeof buf) ? size : s64(sizeof buf));
    appletStorageClose(&st);
    u32 magic, msg;
    memcpy(&magic, buf, 4); memcpy(&msg, buf + 8, 4);
    log("general channel: magic %08X msg %u", magic, msg);
    return magic == 0x534D4153 ? int(msg) : 0;   // "SAMS"
}

// Звуки стандартного меню лежать у romfs qlaunch, а відкрити його може лише сам qlaunch (тобто ми).
// Інтерфейс працює в іншому слоті, тож копіюємо архів звуків на SD; лише якщо його там ще немає чи він інший.
static void cacheMenuSounds() {
    const char* dst = "sdmc:/config/onyxshell/cache/qlaunch.bfsar";
    FsStorage st;
    Result rc = fsOpenDataStorageByCurrentProcess(&st);
    if (R_SUCCEEDED(rc)) rc = romfsMountFromStorage(st, 0, "ql");
    if (R_FAILED(rc)) { log("sounds: own romfs 0x%X", rc); return; }
    FILE* in = fopen("ql:/sound/qlaunch.bfsar", "rb");
    if (in) {
        fseek(in, 0, SEEK_END); const long sz = ftell(in); fseek(in, 0, SEEK_SET);
        struct stat stt;
        if (stat(dst, &stt) == 0 && stt.st_size == sz) log("sounds: cache ok (%ld bytes)", sz);
        else {
            mkdir("sdmc:/config/onyxshell/cache", 0777);
            FILE* out = fopen("sdmc:/config/onyxshell/cache/qlaunch.bfsar.tmp", "wb");
            static char buf[64 << 10];
            long done = 0;
            if (out) { size_t n; while ((n = fread(buf, 1, sizeof buf, in)) > 0) { fwrite(buf, 1, n, out); done += long(n); } fclose(out); }
            if (done == sz) { remove(dst); rename("sdmc:/config/onyxshell/cache/qlaunch.bfsar.tmp", dst); }
            log("sounds: cached %ld of %ld bytes", done, sz);
        }
        fclose(in);
    } else log("sounds: qlaunch.bfsar not found in own romfs");
    romfsUnmount("ql");
}

int main(int, char**) {
    mkdir("sdmc:/config", 0777);
    mkdir("sdmc:/config/onyxshell", 0777);
    bootGuard();
    log("onyxcore start");
    cacheMenuSounds();
    { Result r = appletSetHandlesRequestToDisplay(false); log("handles request to display off: 0x%X", r); }
    { Result r = appletLoadAndApplyIdlePolicySettings(); log("idle policy: 0x%X", r); }
    {
        Result rc = hidsysInitialize();
        if (R_SUCCEEDED(rc)) { hidsysActivateHomeButton(); rc = hidsysAcquireHomeButtonEventHandle(&g_homeEv, true); }
        g_homeOk = R_SUCCEEDED(rc);
        log("home button event: 0x%X", rc);
    }
    ovInit();
    if (!launchUi(FlagBoot)) fallBackToStockMenu("cannot open the interface");

    for (;;) {
        u32 msg;
        while (R_SUCCEEDED(appletGetMessage(&msg))) {
            log("message %u", msg);
            switch (msg) {
            case 20: onHome(); break;
            case 23: case 24: {                                   // утримання живлення: вікно живлення — в onyxoverlay, поверх усього
                Service s;
                if (serviceExists("onyx:pw") && R_SUCCEEDED(smGetService(&s, "onyx:pw"))) { serviceClose(&s); log("power menu -> overlay"); }
                else sendEvent(msg);
                break;
            }
            case 21: onHomeHold(); break;
            // 1 / 2 — передній план / фон самого ядра: ядро йде у фон, щойно поверх нього відкривається будь-яке його вікно,
            // зокрема сам інтерфейс. Інтерфейсу їх не пересилаємо — свої 1 / 2 він отримує від системи сам.
            case 22: case 26:
                if (msg == 22 && (g_windowOpen || !g_uiReady)) { Result rc = appletStartSleepSequence(true); log("sleep (no ui): 0x%X", rc); }
                else sendEvent(msg);
                break;
            case 51: { Result r = appletApproveToDisplay(); log("approve to display: 0x%X", r); break; }
            // Коди за переліком uLaunch (ul::system::AppletMessage): 27 — сон через перегрів, 28 — через низький заряд,
            // 29 — AutoPowerDown (автоматичний сон за бездіяльності з idle:sys), 33 — витягли SD-карту.
            case 27: case 28: case 29: { Result rc = appletStartSleepSequence(true); log("auto/forced sleep (%u): 0x%X", msg, rc); break; }
            case 33: {                                            // усе наше живе на SD: без неї — перезавантаження, як у стандартного меню
                Result rc = appletStartRebootSequence(); log("sd card removed -> reboot: 0x%X", rc);
                if (R_FAILED(rc) && R_SUCCEEDED(bpcInitialize())) bpcRebootSystem();
                break;
            }
            default: break;
            }
            appletProcessMessage(msg);
        }
        for (int gm; (gm = popGeneralChannel()) >= 0;) {
            if (gm == 2) onHome();
            else if (gm == 16) onHomeHold();                    // 16 / 17 — «оверлей показано / сховано» від системного оверлея (наш їх не шле)
            else if (gm == 3) sendEvent(22);
            else if (gm == 5) sendEvent(1005);
            else if (gm == 6) sendEvent(1006);
            else log("general channel %d: not handled", gm);    // 11 — оновлення системи, 32 — запустити гру, 33 — «історія»…
        }
        if (g_homeOk && R_SUCCEEDED(eventWait(&g_homeEv, 0))) { log("HOME (hid)"); onHome(); }

        if (g_hasApp && appletApplicationCheckFinished(&g_app)) {
            Msg m; m.kind = GameExited; m.a = g_appId; m.b = u64(appletApplicationGetExitReason(&g_app));
            log("app finished, reason %lu", (unsigned long)m.b);
            appletApplicationClose(&g_app);
            g_hasApp = false; g_appId = 0;
            send(m);
            Result rc = appletRequestToGetForeground();
            log("menu to foreground: 0x%X", rc);
        }
        pollUi();
        pollSystemWindow();
        ovPoll();
        if (!g_bootMarked && g_readyAt >= 0 && nowSec() - g_readyAt > 5) {   // інтерфейс живе 5 с — старт вдався
            if (FILE* f = fopen(kGuard, "w")) { fputs("0", f); fclose(f); }
            g_bootMarked = true;
            log("boot ok");
        }
        svcSleepThread(10000000ULL);
    }
}
