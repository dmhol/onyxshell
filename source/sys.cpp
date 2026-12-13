#include "sys.hpp"
#include "i18n.hpp"
#include <thread>
#include <functional>
#include <memory>
#include <cstring>
#include <cstdio>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <cctype>
#include <cstdarg>
#include <algorithm>
#include <malloc.h>

namespace sys {

static bool okNs, okPdm, okAcc, okPsm, okNifm, okLbl, okAud, okTs, okSetsys, okSpl, okBpc, okCaps, okSet, okSetcal;
static bool tsNew = false;

void init() {
    okNs     = R_SUCCEEDED(nsInitialize());
    okPdm    = R_SUCCEEDED(pdmqryInitialize());
    okAcc    = R_SUCCEEDED(accountInitialize(AccountServiceType_System));
    okPsm    = R_SUCCEEDED(psmInitialize());
    okNifm   = R_SUCCEEDED(nifmInitialize(NifmServiceType_System));
    okLbl    = R_SUCCEEDED(lblInitialize());
    okAud    = R_SUCCEEDED(audctlInitialize());
    okTs     = R_SUCCEEDED(tsInitialize());
    okSetsys = R_SUCCEEDED(setsysInitialize());
    okSpl    = R_SUCCEEDED(splInitialize());
    okBpc    = R_SUCCEEDED(bpcInitialize());
    okCaps   = R_SUCCEEDED(capsaInitialize());
    okSet    = R_SUCCEEDED(setInitialize());
    okSetcal = R_SUCCEEDED(setcalInitialize());
    tsNew    = hosversionAtLeast(10, 0, 0);
}

static std::thread loader;
static std::mutex gamesMx;
static std::vector<Game> loaded;
static std::atomic<bool> ready{ false };

void exit() {
    if (loader.joinable()) loader.join();
    if (okSetcal) setcalExit();
    if (okSet) setExit();
    if (okCaps) capsaExit();
    if (okBpc) bpcExit();
    if (okSpl) splExit();
    if (okSetsys) setsysExit();
    if (okTs) tsExit();
    if (okAud) audctlExit();
    if (okLbl) lblExit();
    if (okNifm) nifmExit();
    if (okPsm) psmExit();
    if (okAcc) accountExit();
    if (okPdm) pdmqryExit();
    if (okNs) nsExit();
}

static void fillStats(Game& g, AccountUid user) {
    if (!okPdm) return;
    PdmPlayStatistics st{};
    Result rc = accountUidIsValid(&user)
        ? pdmqryQueryPlayStatisticsByApplicationIdAndUserAccountId(g.id, user, false, &st)
        : pdmqryQueryPlayStatisticsByApplicationId(g.id, false, &st);
    if (R_FAILED(rc)) { g.lastPlayed = 0; g.playMinutes = 0; g.launches = 0; return; }
    g.lastPlayed  = st.total_launches ? st.last_timestamp_user : 0;
    g.playMinutes = st.playtime / 60000000000ULL;
    g.launches    = st.total_launches;
}

void refreshStats(std::vector<Game>& games, AccountUid user) { for (auto& g : games) fillStats(g, user); }

void startLoadingGames(AccountUid user) {
    if (loader.joinable()) loader.join();
    ready = false;
    loader = std::thread([user] {
        std::vector<Game> out;
        if (okNs) {
            auto data = std::make_unique<NsApplicationControlData>();
            std::vector<NsApplicationRecord> recs(64);
            s32 offset = 0, count = 0;
            while (R_SUCCEEDED(nsListApplicationRecord(recs.data(), s32(recs.size()), offset, &count)) && count > 0) {
                for (s32 i = 0; i < count; i++) {
                    u64 size = 0;
                    if (R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_Storage, recs[i].application_id,
                                                             data.get(), sizeof(*data), &size)) || size < sizeof(NacpStruct))
                        continue;
                    Game g;
                    g.id = recs[i].application_id;
                    NacpLanguageEntry* lang = nullptr;
                    if (R_SUCCEEDED(nacpGetLanguageEntry(&data->nacp, &lang)) && lang) g.name = lang->name;
                    if (g.name.empty()) { char b[32]; snprintf(b, sizeof b, "%016lX", g.id); g.name = b; }
                    g.version = data->nacp.display_version;
                    g.startupUser = data->nacp.startup_user_account;
                    size_t iconSize = size - sizeof(NacpStruct);
                    g.iconJpg.assign(data->icon, data->icon + std::min<size_t>(iconSize, sizeof(data->icon)));
                    fillStats(g, user);
                    out.push_back(std::move(g));
                }
                offset += count;
            }
        }
        std::lock_guard<std::mutex> lk(gamesMx);
        loaded = std::move(out);
        ready = true;
    });
}

bool gamesReady() { return ready; }

std::vector<Game> takeGames() {
    std::lock_guard<std::mutex> lk(gamesMx);
    ready = false;
    return std::move(loaded);
}

Power power() {
    Power p;
    if (!okPsm) { p.percent = 100; return p; }
    u32 pc = 0; PsmChargerType ct = PsmChargerType_Unconnected;
    psmGetBatteryChargePercentage(&pc);
    psmGetChargerType(&ct);
    p.percent = int(pc);
    bool enough = false;
    psmIsEnoughPowerSupplied(&enough);                        // у доку живлення йде через док — тип зарядки може бути «не під'єднано»
    p.charger = ct != PsmChargerType_Unconnected || enough;
    p.charging = p.charger && pc < 100;
    // режим дока: питаємо am напряму (CommonStateGetter, cmd 5 GetOperationMode) — кеш libnx для системного меню може не оновлюватись
    u8 mode = 0;
    if (R_SUCCEEDED(serviceDispatchOut(appletGetServiceSession_CommonStateGetter(), 5, mode))) p.docked = mode == AppletOperationMode_Console;
    else p.docked = appletGetOperationMode() == AppletOperationMode_Console;
    return p;
}

Net net() {
    Net n;
    if (!okNifm) return n;
    bool en = true;
    if (R_SUCCEEDED(nifmIsWirelessCommunicationEnabled(&en))) n.wifiEnabled = en;
    NifmInternetConnectionType type; u32 strength = 0; NifmInternetConnectionStatus st;
    if (R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &st))) {
        n.connected = st == NifmInternetConnectionStatus_Connected;
        n.bars = n.connected ? int(std::min<u32>(strength, 3)) : 0;
        if (type == NifmInternetConnectionType_Ethernet && n.connected) n.bars = 3;
    }
    return n;
}

Pads pads() {
    Pads p;
    u32 hh = hidGetNpadStyleSet(HidNpadIdType_Handheld);
    p.handheld = hh & HidNpadStyleTag_NpadHandheld;
    u32 st = hidGetNpadStyleSet(HidNpadIdType_No1);
    HidPowerInfo l{}, r{}, s{};
    if (st & HidNpadStyleTag_NpadJoyDual) {
        hidGetNpadPowerInfoSplit(HidNpadIdType_No1, &l, &r);
        p.left = l.is_powered || l.battery_level > 0; p.right = r.is_powered || r.battery_level > 0;
        p.left = true; p.right = true;
        p.leftBat = int(l.battery_level); p.rightBat = int(r.battery_level);
    } else if (st & HidNpadStyleTag_NpadFullKey) {
        hidGetNpadPowerInfoSingle(HidNpadIdType_No1, &s);
        p.pro = true; p.proBat = int(s.battery_level);
    } else if (st & HidNpadStyleTag_NpadJoyLeft) {
        hidGetNpadPowerInfoSingle(HidNpadIdType_No1, &s);
        p.left = true; p.leftBat = int(s.battery_level);
    } else if (st & HidNpadStyleTag_NpadJoyRight) {
        hidGetNpadPowerInfoSingle(HidNpadIdType_No1, &s);
        p.right = true; p.rightBat = int(s.battery_level);
    }
    if (p.handheld) { p.left = p.right = false; }
    return p;
}

bool hasBrightness() { return okLbl; }
float brightness() { float v = 0.5f; if (okLbl) lblGetCurrentBrightnessSetting(&v); return v; }
void setBrightness(float v) { if (okLbl) lblSetCurrentBrightnessSetting(std::clamp(v, 0.f, 1.f)); }

bool hasVolume() { float v; return okAud && R_SUCCEEDED(audctlGetSystemOutputMasterVolume(&v)); }
float volume() { float v = 0.5f; if (okAud) audctlGetSystemOutputMasterVolume(&v); return v; }
void setVolume(float v) { if (okAud) audctlSetSystemOutputMasterVolume(std::clamp(v, 0.f, 1.f)); }

bool wifiEnabled() { bool e = true; if (okNifm) nifmIsWirelessCommunicationEnabled(&e); return e; }
void setWifi(bool on) { if (okNifm) nifmSetWirelessCommunicationEnabled(on); }
bool bluetoothEnabled() { bool e = true; if (okSetsys) setsysGetBluetoothEnableFlag(&e); return e; }
void setBluetooth(bool on) { if (okSetsys) setsysSetBluetoothEnableFlag(on); }

float temperatureC() {
    if (!okTs) return 0;
    if (tsNew) {
        TsSession s; float t = 0;
        if (R_SUCCEEDED(tsOpenSession(&s, TsDeviceCode_LocationExternal))) { tsSessionGetTemperature(&s, &t); tsSessionClose(&s); }
        return t;
    }
    s32 t = 0; tsGetTemperature(TsLocation_External, &t); return float(t);
}

void storage(NcmStorageId id, s64& freeB, s64& totalB) {
    freeB = totalB = 0;
    if (!okNs) return;
    nsGetFreeSpaceSize(id, &freeB);
    nsGetTotalSpaceSize(id, &totalB);
}

std::string firmware() {
    SetSysFirmwareVersion v{};
    if (okSetsys && R_SUCCEEDED(setsysGetFirmwareVersion(&v))) return v.display_version;
    return "—";
}

std::string atmosphere() {
    u64 v = 0;
    if (!okSpl || R_FAILED(splGetConfig(SplConfigItem(65000), &v))) return "—";
    char b[32]; snprintf(b, sizeof b, "%u.%u.%u", unsigned((v >> 56) & 0xFF), unsigned((v >> 48) & 0xFF), unsigned((v >> 40) & 0xFF));
    return b;
}

bool rebootGoesToPayload() { return access("sdmc:/atmosphere/reboot_payload.bin", F_OK) == 0; }

std::vector<User> users() {
    std::vector<User> out;
    if (!okAcc) return out;
    AccountUid uids[ACC_USER_LIST_SIZE]; s32 n = 0;
    if (R_FAILED(accountListAllUsers(uids, ACC_USER_LIST_SIZE, &n))) return out;
    for (s32 i = 0; i < n; i++) {
        User u; u.uid = uids[i];
        AccountProfile prof;
        if (R_SUCCEEDED(accountGetProfile(&prof, uids[i]))) {
            AccountUserData ud; AccountProfileBase base;
            if (R_SUCCEEDED(accountProfileGet(&prof, &ud, &base))) u.name = base.nickname;
            u32 sz = 0;
            if (R_SUCCEEDED(accountProfileGetImageSize(&prof, &sz)) && sz > 0 && sz < 0x100000) {
                u.avatarJpg.resize(sz);
                u32 got = 0;
                if (R_FAILED(accountProfileLoadImage(&prof, u.avatarJpg.data(), sz, &got))) u.avatarJpg.clear();
                else u.avatarJpg.resize(got);
            }
            accountProfileClose(&prof);
        }
        if (u.name.empty()) u.name = T("Гравець");
        out.push_back(std::move(u));
    }
    return out;
}

AccountUid lastUser() {
    AccountUid u{};
    if (okAcc) accountGetLastOpenedUser(&u);
    return u;
}

// ---------- налаштування консолі ----------
std::string deviceName() {
    SetSysDeviceNickName n{};
    if (okSetsys && R_SUCCEEDED(setsysGetDeviceNickname(&n))) return n.nickname;
    return "";
}
void setDeviceName(const std::string& s) {
    if (!okSetsys || s.empty()) return;
    SetSysDeviceNickName n{};
    strncpy(n.nickname, s.c_str(), sizeof n.nickname - 1);
    setsysSetDeviceNickname(&n);
}

// біти SleepSettings::flags: 0 — засинати під час відео, 1 — прокидатися при під'єднанні/від'єднанні живлення
Sleep sleepSettings() {
    Sleep s; SetSysSleepSettings r{};
    if (okSetsys && R_SUCCEEDED(setsysGetSleepSettings(&r))) {
        s.handheld = r.handheld_sleep_plan; s.console = r.console_sleep_plan;
        s.media = r.flags & 1; s.wakeOnPower = r.flags & 2;
    }
    return s;
}
void setSleepSettings(const Sleep& s) {
    if (!okSetsys) return;
    SetSysSleepSettings r{};
    setsysGetSleepSettings(&r);
    r.handheld_sleep_plan = s.handheld; r.console_sleep_plan = s.console;
    r.flags = (r.flags & ~3u) | (s.media ? 1u : 0u) | (s.wakeOnPower ? 2u : 0u);
    setsysSetSleepSettings(&r);
}

bool albumOnSd() { SetSysPrimaryAlbumStorage v = SetSysPrimaryAlbumStorage_SdCard; if (okSetsys) setsysGetPrimaryAlbumStorage(&v); return v == SetSysPrimaryAlbumStorage_SdCard; }
void setAlbumOnSd(bool sd) { if (okSetsys) setsysSetPrimaryAlbumStorage(sd ? SetSysPrimaryAlbumStorage_SdCard : SetSysPrimaryAlbumStorage_Nand); }

// однакова форма для простих прапорців setsys
#define NXS_FLAG(getName, setName, getFn, setFn, def) \
    bool getName() { bool v = def; if (okSetsys) getFn(&v); return v; } \
    void setName(bool on) { if (okSetsys) setFn(on); }
NXS_FLAG(nfcEnabled,   setNfc,          setsysGetNfcEnableFlag,                   setsysSetNfcEnableFlag,                   true)
NXS_FLAG(usb3Enabled,  setUsb3,         setsysGetUsb30EnableFlag,                 setsysSetUsb30EnableFlag,                 false)
NXS_FLAG(autoUpdate,   setAutoUpdate,   setsysGetAutoUpdateEnableFlag,            setsysSetAutoUpdateEnableFlag,            true)
NXS_FLAG(autoDownload, setAutoDownload, setsysGetAutomaticApplicationDownloadFlag, setsysSetAutomaticApplicationDownloadFlag, true)
NXS_FLAG(infoUpload,   setInfoUpload,   setsysGetConsoleInformationUploadFlag,    setsysSetConsoleInformationUploadFlag,    true)
#undef NXS_FLAG

std::vector<u64> languages() {
    std::vector<u64> out;
    if (!okSet) return out;
    u64 codes[SetLanguage_Total + 8]; s32 n = 0;
    if (R_SUCCEEDED(setGetAvailableLanguageCodes(&n, codes, sizeof codes / sizeof codes[0]))) out.assign(codes, codes + n);
    return out;
}
u64 language() { u64 c = 0; if (okSet) setGetSystemLanguage(&c); return c; }
void setLanguage(u64 code) { if (okSetsys) setsysSetLanguageCode(code); }

// Назви мов — мовою оболонки (у шрифті немає китайських, японських і корейських літер)
std::string languageName(u64 code) {
    static const char* names[SetLanguage_Total] = {
        "Японська", "Англійська (США)", "Французька", "Німецька", "Італійська", "Іспанська", "Китайська (спрощена)",
        "Корейська", "Нідерландська", "Португальська", "Російська", "Китайська (традиційна)", "Англійська (Британія)",
        "Французька (Канада)", "Іспанська (Латинська Америка)", "Китайська (спрощена)", "Китайська (традиційна)",
        "Португальська (Бразилія)" };
    SetLanguage l;
    if (okSet && R_SUCCEEDED(setMakeLanguage(code, &l)) && l < SetLanguage_Total) return T(names[l]);
    char b[9] = {}; memcpy(b, &code, 8); return b;
}

std::string region() {
    static const char* names[] = { "Японія", "Америка", "Європа", "Австралія", "Гонконг / Тайвань / Корея", "Китай" };
    SetRegion r;
    if (okSet && R_SUCCEEDED(setGetRegionCode(&r)) && int(r) >= 0 && int(r) < 6) return T(names[r]);
    return "—";
}

std::string serial() {
    SetSysSerialNumber s{};
    if (okSetsys && R_SUCCEEDED(setsysGetSerialNumber(&s)) && s.number[0]) return s.number;
    return "—";
}

std::string ssid() {
    if (!okNifm) return "";
    NifmInternetConnectionType type; u32 strength; NifmInternetConnectionStatus st;
    if (R_FAILED(nifmGetInternetConnectionStatus(&type, &strength, &st)) || st != NifmInternetConnectionStatus_Connected) return "";
    if (type == NifmInternetConnectionType_Ethernet) return T("Дротова мережа");
    auto p = std::make_unique<NifmNetworkProfileData>();
    if (R_FAILED(nifmGetCurrentNetworkProfile(p.get()))) return "Wi-Fi";
    std::string s(p->wireless_setting_data.ssid, strnlen(p->wireless_setting_data.ssid, sizeof p->wireless_setting_data.ssid));
    return s.empty() ? "Wi-Fi" : s;
}

std::string ipAddress() {
    u32 a = 0;
    if (!okNifm || R_FAILED(nifmGetCurrentIpAddress(&a)) || !a) return "—";
    char b[20]; snprintf(b, sizeof b, "%u.%u.%u.%u", a & 0xFF, (a >> 8) & 0xFF, (a >> 16) & 0xFF, a >> 24);
    return b;
}

std::string macAddress() {
    SetCalMacAddress m{};
    if (!okSetcal || R_FAILED(setcalGetWirelessLanMacAddress(&m))) return "—";
    char b[24]; snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", m.addr[0], m.addr[1], m.addr[2], m.addr[3], m.addr[4], m.addr[5]);
    return b;
}

// ---------- системні вікна ----------
int connectNetwork() {
    if (!okNifm) return -1;
    NifmRequest r;
    if (R_FAILED(nifmCreateRequest(&r, true))) return -1;
    nifmRequestSubmitAndWait(&r);
    bool ok = R_SUCCEEDED(nifmGetResult(&r));
    Result rc = ok ? 0 : nifmLaHandleNetworkRequestResult(&r);   // немає з'єднання — система показує вікно вибору мережі
    log("connect network: ok=%d rc=0x%X", ok, rc);
    nifmRequestClose(&r);
    return ok ? 0 : 1;
}

bool createUser() { return R_SUCCEEDED(pselShowUserCreator()); }
bool editUserName(AccountUid uid) { return R_SUCCEEDED(pselShowUserNicknameEditor(uid)); }
bool editUserIcon(AccountUid uid) { return R_SUCCEEDED(pselShowUserIconEditor(uid)); }

bool updateControllers() {
    HidLaControllerFirmwareUpdateArg arg{};
    return R_SUCCEEDED(hidLaShowControllerFirmwareUpdateForSystem(&arg, HidLaControllerSupportCaller_System));
}

bool showAmiibo(Amiibo what) {
    NfpLaAmiiboSettingsStartParam p{};
    NfcDeviceHandle h{};
    Result rc;
    switch (what) {
    case AmiiboOwner:   rc = nfpLaStartNicknameAndOwnerSettings(&p, nullptr, nullptr, nullptr, &h, nullptr, nullptr); break;
    case AmiiboErase:   rc = nfpLaStartGameDataEraser(&p, nullptr, nullptr, &h); break;
    case AmiiboRestore: rc = nfpLaStartRestorer(&p, nullptr, nullptr, &h); break;
    default:            rc = nfpLaStartFormatter(&p, nullptr, &h); break;
    }
    log("amiibo %d: 0x%X", int(what), rc);
    return R_SUCCEEDED(rc);
}

// ---------- сумісність з утилітами ----------
static const struct { const char* n; u64 k; } KEYS[] = {
    { "A", HidNpadButton_A }, { "B", HidNpadButton_B }, { "X", HidNpadButton_X }, { "Y", HidNpadButton_Y },
    { "LS", HidNpadButton_StickL }, { "RS", HidNpadButton_StickR }, { "L", HidNpadButton_L }, { "R", HidNpadButton_R },
    { "ZL", HidNpadButton_ZL }, { "ZR", HidNpadButton_ZR }, { "PLUS", HidNpadButton_Plus }, { "MINUS", HidNpadButton_Minus },
    { "DLEFT", HidNpadButton_Left }, { "DUP", HidNpadButton_Up }, { "DRIGHT", HidNpadButton_Right }, { "DDOWN", HidNpadButton_Down },
    { "SL", HidNpadButton_AnySL }, { "SR", HidNpadButton_AnySR } };

static u64 parseKey(std::string s) {
    for (auto& c : s) c = toupper((unsigned char)c);
    for (auto& k : KEYS) if (s == k.n) return k.k;
    return 0;
}

std::string keyName(u64 key) {
    std::string out;
    for (auto& k : KEYS) if (key & k.k) { if (!out.empty()) out += "+"; out += k.n; key &= ~k.k; }
    return out;
}

// значення ключа з ini: секція може бути порожньою — тоді перший збіг у файлі
static std::string iniValue(const char* path, const char* section, const char* key) {
    FILE* f = fopen(path, "r");
    if (!f) return "";
    char line[512]; std::string cur, out; bool found = false;
    while (!found && fgets(line, sizeof line, f)) {
        std::string l = line;
        while (!l.empty() && (l.back() == '\n' || l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (l.empty() || l[0] == ';' || l[0] == '#') continue;
        if (l[0] == '[') { cur = l.substr(1, l.find(']') - 1); continue; }
        size_t eq = l.find('=');
        if (eq == std::string::npos || (section[0] && cur != section)) continue;
        std::string k = l.substr(0, eq);
        while (!k.empty() && k.back() == ' ') k.pop_back();
        if (k == key) { out = l.substr(eq + 1); while (!out.empty() && out[0] == ' ') out.erase(0, 1); found = true; }
    }
    fclose(f);
    return out;
}

u64 overlayCombo() {
    std::string c = iniValue("sdmc:/config/ultrahand/config.ini", "ultrahand", "key_combo");
    if (c.empty()) c = iniValue("sdmc:/config/tesla/config.ini", "tesla", "key_combo");
    if (c.empty()) return 0;
    u64 mask = 0; size_t p = 0;
    while (p <= c.size()) { size_t e = c.find('+', p); if (e == std::string::npos) e = c.size(); mask |= parseKey(c.substr(p, e - p)); p = e + 1; }
    return mask;
}

HblKey hblKey() {
    HblKey h;
    std::string v = iniValue("sdmc:/atmosphere/config/override_config.ini", "hbl_config", "override_key");
    if (v.empty()) v = "!R";                              // типове значення Atmosphère
    bool inv = v[0] == '!';
    h.key = parseKey(inv ? v.substr(1) : v);
    h.needHeld = !inv && h.key;                           // без «!» — hbmenu лише з утриманою кнопкою
    return h;
}

// libnx при старті резервує під купу всю доступну процесу пам'ять, тож UsedMemorySize показує резерв, а не споживання.
// Реальне споживання — з malloc: uordblks зайнято зараз, arena — до скількох купа доростала (назад вона не зменшується).
u64 usedMemoryMB() { return u64(mallinfo().uordblks) >> 20; }
u64 peakMemoryMB() { return u64(mallinfo().arena) >> 20; }
u64 reservedMemoryMB() {
    u64 used = 0;
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    return used >> 20;
}

// ---------- яке HOME-меню запускається ----------
static const char* kHomeOn  = "sdmc:/atmosphere/contents/0100000000001000/exefs.nsp";
static const char* kHomeOff = "sdmc:/atmosphere/contents/0100000000001000/exefs.nsp.off";

Home homeState() {
    if (access(kHomeOn, F_OK) == 0) return Home::Shell;
    if (access(kHomeOff, F_OK) == 0) return Home::Original;
    return Home::NotInstalled;
}

bool useOriginalHome() {
    if (access(kHomeOn, F_OK) != 0) return access(kHomeOff, F_OK) == 0;
    remove(kHomeOff);                                   // стара вимкнена копія не завадить
    int r = rename(kHomeOn, kHomeOff);
    log("use original HOME: %d", r);
    return r == 0;
}

bool useShellHome() {
    if (access(kHomeOn, F_OK) == 0) return true;
    int r = rename(kHomeOff, kHomeOn);
    log("use onyxshell HOME: %d", r);
    return r == 0;
}

bool deleteGame(u64 id) {
    if (!okNs) return false;
    Result rc = nsDeleteApplicationCompletely(id);
    log("delete %016lX: 0x%X", id, rc);
    return R_SUCCEEDED(rc);
}

bool canLaunch() { return appletGetAppletType() == AppletType_Application; }
bool launch(u64 id) { return R_SUCCEEDED(appletRequestLaunchApplication(id, nullptr)); }
void reboot() { if (okBpc) bpcRebootSystem(); }
void shutdown() { if (okBpc) bpcShutdownSystem(); }

bool keyboard(std::string& inout, const char* guide) {
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) return false;
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetGuideText(&kbd, guide);
    swkbdConfigSetInitialText(&kbd, inout.c_str());
    char out[256] = {};
    Result rc = swkbdShow(&kbd, out, sizeof out);
    swkbdClose(&kbd);
    if (R_FAILED(rc)) return false;
    inout = out;
    return true;
}

// Системні вікна: у HOME-меню — їхні варіанти «для системи», звичайні (як для гри) там зависають або не працюють
void showControllers() {
    HidLaControllerSupportArg arg;
    hidLaCreateControllerSupportArg(&arg);
    HidLaControllerSupportResultInfo res;
#ifdef NXS_QLAUNCH
    Result rc = hidLaShowControllerSupportForSystem(&res, &arg, false);
#else
    Result rc = hidLaShowControllerSupport(&res, &arg);
#endif
    log("controllers: 0x%X", rc);
}

void showAlbum() {
#ifdef NXS_QLAUNCH
    LibAppletArgs args;
    libappletArgsCreate(&args, 0x10000);
    libappletArgsSetPlayStartupSound(&args, true);
    // Режим «для HOME-меню» (2) на цій прошивці падає на старті (2168-0002, звернення за нульовою адресою):
    // Альбом чекає від стандартного меню щось, чого ми не даємо. Звичайний режим «усі знімки» (1) — як у програм.
    u8 mode = AlbumLaArg_ShowAllAlbumFiles;
    Result rc = libappletLaunch(AppletId_LibraryAppletPhotoViewer, &args, &mode, sizeof mode, nullptr, 0, nullptr);
    log("album (photo viewer, all files): 0x%X", rc);   // 0x5D59 — закрито примусово (наприклад, по HOME); повторно не відкриваємо
#else
    Result rc = albumLaShowAllAlbumFiles();
    log("album: 0x%X", rc);
#endif
}

// ---------- системні вікна й HOME ----------
// libnx чекає на кожне системне вікно, питаючи appletHolderCheckFinished (клавіатура — у власному циклі),
// а наприкінці викликає appletHolderJoin. Обидві підміняє компоновщик (-Wl,--wrap): на кожне «вікно вже закрилось?»
// ми слухаємо систему і по HOME просимо вікно закритися (як стандартне меню й uLaunch, таймаут 15 с).
static std::function<bool()> g_pump;
static AppletHolder* g_asked = nullptr;               // вікно, яке вже попросили закритися
void setAppletPump(std::function<bool()> pump) { g_pump = std::move(pump); }

// Перед кожним системним вікном оновити «кадр того, хто викликав» — його вікна (Альбом, клавіатура…) показують позаду себе.
// Стандартне HOME-меню робить це перед відкриттям вікна; без нього Альбом ~30 с чекає кадр і падає (2168-0002).
extern "C" Result __real_appletCreateLibraryApplet(AppletHolder* h, AppletId id, LibAppletMode mode);
extern "C" Result __wrap_appletCreateLibraryApplet(AppletHolder* h, AppletId id, LibAppletMode mode) {
#ifdef NXS_QLAUNCH
    Result cap = appletUpdateCallerAppletCaptureImage();
    log("applet %d: caller capture 0x%X", int(id), cap);
#endif
    Result rc = __real_appletCreateLibraryApplet(h, id, mode);
    log("applet %d: create 0x%X", int(id), rc);
    return rc;
}

extern "C" bool __real_appletHolderCheckFinished(AppletHolder* h);
extern "C" bool __wrap_appletHolderCheckFinished(AppletHolder* h) {
    bool done = __real_appletHolderCheckFinished(h);
    if (!done && g_pump && g_asked != h && g_pump()) {
        Result rc = appletHolderRequestExitOrTerminate(h, 15000000000ULL);
        log("HOME while applet open: request exit 0x%X", rc);
        g_asked = h;
    }
    return done;
}

extern "C" void __real_appletHolderJoin(AppletHolder* h);
extern "C" void __wrap_appletHolderJoin(AppletHolder* h) {
    if (g_pump) while (!appletHolderCheckFinished(h)) svcSleepThread(10000000ULL);   // поки чекаємо — слухаємо HOME
    __real_appletHolderJoin(h);
    if (g_asked == h) g_asked = nullptr;
}

// ---------- вібрація ----------
static HidVibrationDeviceHandle vhHand[2], vhDual[2], vhFull[1];
static bool vInit = false;
static u64 vStopAt = 0;
static int vActive = 0;   // 0 — нічого, 1 — handheld, 2 — dual, 3 — full

static void vSend(int which, HidVibrationValue val) {
    HidVibrationValue v[2] = { val, val };
    if (which == 1) hidSendVibrationValues(vhHand, v, 2);
    if (which == 2) hidSendVibrationValues(vhDual, v, 2);
    if (which == 3) hidSendVibrationValues(vhFull, v, 1);
}

static int vTarget() {
    if (!vInit) {
        hidInitializeVibrationDevices(vhHand, 2, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld);
        hidInitializeVibrationDevices(vhDual, 2, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyDual);
        hidInitializeVibrationDevices(vhFull, 1, HidNpadIdType_No1, HidNpadStyleTag_NpadFullKey);
        vInit = true;
    }
    u32 st = hidGetNpadStyleSet(HidNpadIdType_No1);
    return (hidGetNpadStyleSet(HidNpadIdType_Handheld) & HidNpadStyleTag_NpadHandheld) ? 1
         : (st & HidNpadStyleTag_NpadJoyDual) ? 2 : (st & HidNpadStyleTag_NpadFullKey) ? 3 : 0;
}

static void vPulse(HidVibrationValue v, u64 ns) {
    int which = vTarget();
    if (!which) return;
    vSend(which, v);
    vActive = which;
    vStopAt = armGetSystemTick() + armNsToTicks(ns);
}

// Рух вибору: ледь відчутний м'який «тік» — низька частота, коротко, без дзижчання.
void vibrateTick()  { vPulse({ 0.14f, 150.f, 0.08f, 300.f }, 12000000ULL); }
// Натискання: трохи глибший і довший «тук».
void vibratePress() { vPulse({ 0.30f, 110.f, 0.12f, 220.f }, 20000000ULL); }

void vibrateUpdate() {
    if (vActive && armGetSystemTick() >= vStopAt) { vSend(vActive, { 0.f, 160.f, 0.f, 320.f }); vActive = 0; }
}

// ---------- журнал і Альбом ----------
void log(const char* fmt, ...) {
    FILE* f = fopen("sdmc:/config/onyxshell/shell.log", "a");
    if (!f) return;
    u64 ms = armTicksToNs(armGetSystemTick()) / 1000000ULL;
    fprintf(f, "[%8lu] ", (unsigned long)ms);
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f);
    fclose(f);
}

u64 albumCount() {
    if (!okCaps) return 0;
    u64 a = 0, b = 0;
    capsaGetAlbumFileCount(CapsAlbumStorage_Sd, &a);
    capsaGetAlbumFileCount(CapsAlbumStorage_Nand, &b);
    return a + b;
}

#ifdef NXS_QLAUNCH
// ---------- гра як у системного меню ----------
namespace game {
static AppletApplication app;
static bool has = false;
static u64 curId = 0;

int start(u64 appId, u8 startupUser) {
    AccountUid uid{};
    if (startupUser) {
        // системне вікно «Хто грає?»; is_skip_enabled — як у стандартному меню: з одним профілем
        // або з увімкненим пропуском у налаштуваннях вікно не показується
        PselUserSelectionSettings set{};
        set.is_skip_enabled = 1;
        Result rc = pselShowUserSelectorForLauncher(&uid, &set, appId);
        log("user selector: rc=0x%X valid=%d", rc, accountUidIsValid(&uid));
        if (R_FAILED(rc) || !accountUidIsValid(&uid)) return 0;   // скасовано
    }
    Result rc = appletCreateApplication(&app, appId);
    log("create app %016lX: 0x%X", appId, rc);
    if (R_FAILED(rc)) return -1;
    if (accountUidIsValid(&uid)) {
        // параметр запуску PreselectedUser (формат — як читає accountGetPreselectedUser у libnx)
        struct { u32 magic; u8 selected; u8 pad[3]; AccountUid uid; u8 unk[0x70]; } pu{};
        pu.magic = 0xC79497CA; pu.selected = 1; pu.uid = uid;
        AppletStorage st;
        if (R_SUCCEEDED(appletCreateStorage(&st, sizeof pu))) {
            appletStorageWrite(&st, 0, &pu, sizeof pu);
            rc = appletApplicationPushLaunchParameter(&app, AppletLaunchParameterKind_PreselectedUser, &st);
            log("push preselected user: 0x%X", rc);
        }
    }
    appletUnlockForeground();                                  // як стандартне меню/uLaunch: дозволити грі забрати екран
    rc = appletApplicationStart(&app);
    log("start: 0x%X", rc);
    if (R_FAILED(rc)) { appletApplicationClose(&app); return -1; }
    has = true; curId = appId;
    rc = appletApplicationRequestForApplicationToGetForeground(&app);
    log("to foreground: 0x%X", rc);
    return 1;
}

bool active() { return has; }
u64 id() { return has ? curId : 0; }

void toForeground() {
    if (!has) return;
    Result rc = appletApplicationRequestForApplicationToGetForeground(&app);
    log("resume: 0x%X", rc);
}

void close() {
    if (!has) return;
    appletApplicationTerminateAllLibraryApplets(&app);         // спершу вікна, відкриті грою
    Result rc = appletApplicationRequestExit(&app);
    log("request exit: 0x%X", rc);
    for (int i = 0; i < 150 && !appletApplicationCheckFinished(&app); i++) svcSleepThread(20000000ULL);   // до 3 с
    if (!appletApplicationCheckFinished(&app)) { rc = appletApplicationTerminate(&app); log("terminate: 0x%X", rc); }
    appletApplicationClose(&app);
    has = false; curId = 0;
}

int poll() {
    if (!has || !appletApplicationCheckFinished(&app)) return -1;
    int reason = int(appletApplicationGetExitReason(&app));
    log("app finished, reason %d", reason);
    appletApplicationClose(&app);
    has = false; curId = 0;
    return reason;
}
} // namespace game

// HOME у грі: am на цій прошивці не надсилає системному меню ні повідомлення, ні запису в загальний канал,
// тому слухаємо саму кнопку через hid:sys (так робить і Tesla/Ultrahand)
static Event homeEv;
static bool homeOk = false, homeWasDown = false;

bool homeButtonInit() {
    Result rc = hidsysInitialize();
    if (R_SUCCEEDED(rc)) { hidsysActivateHomeButton(); rc = hidsysAcquireHomeButtonEventHandle(&homeEv, true); }
    homeOk = R_SUCCEEDED(rc);
    log("home button event: 0x%X", rc);
    return homeOk;
}

bool homeButtonPressed() {
    if (!homeOk) return false;
    // діагностика: стан кнопки з пам'яті hid — пишемо в журнал кожну зміну, навіть без події
    HidHomeButtonState st[1] = {};
    size_t n = hidGetHomeButtonStates(st, 1);
    bool down = n > 0 && st[0].buttons != 0;
    if (down != homeWasDown) { log("home state: n=%u buttons=0x%lX", unsigned(n), (unsigned long)st[0].buttons); homeWasDown = down; if (down) return true; }
    if (R_FAILED(eventWait(&homeEv, 0))) return false;
    // подія прийшла: вважаємо натисканням, навіть якщо стан не читається (пауза від повтору — у викликача)
    log("home event: n=%u buttons=0x%lX", unsigned(n), (unsigned long)st[0].buttons);
    return true;
}

void menuToForeground() { Result rc = appletRequestToGetForeground(); log("menu to foreground: 0x%X", rc); }
void sleepNow() { Result rc = appletStartSleepSequence(true); log("sleep: 0x%X", rc); }

int popGeneralChannel() {
    AppletStorage st;
    if (R_FAILED(appletPopFromGeneralChannel(&st))) return -1;
    u8 buf[0x10] = {}; s64 size = 0;
    appletStorageGetSize(&st, &size);
    appletStorageRead(&st, 0, buf, std::min<s64>(size, sizeof buf));
    appletStorageClose(&st);
    u32 magic, ver, msg;
    memcpy(&magic, buf, 4); memcpy(&ver, buf + 4, 4); memcpy(&msg, buf + 8, 4);
    log("general channel: size %ld magic %08X ver %u msg %u", (long)size, magic, ver, msg);
    return magic == 0x534D4153 ? int(msg) : 0;   // "SAMS"
}
#endif

} // namespace sys
