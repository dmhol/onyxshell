#include "uiport.hpp"
#include "sys.hpp"
#include <atomic>
#include <deque>
#include <mutex>
#include <cstdio>
#include <cstring>

int runApp();
extern "C" void __libnx_init_time(void);

namespace uiport {
using homeipc::Msg;
static std::mutex mx;
static std::deque<Msg> in, out;
static Msg init; static bool hasInit = false;
static std::atomic<bool> isParked{ false }, isDead{ false };
static std::atomic<void*> uiTls{ nullptr };
static UEvent wake;
static Thread thread; static bool started = false;

// Шрифти, значки й шейдери — у romfs тієї самої onyxshell.nro, що лежить на SD
static bool mountRomfs() {
    FILE* f = fopen(homeipc::UI_NRO, "rb");
    if (!f) return false;
    u32 size = 0; u8 aset[0x38] = {}; u64 off = 0;
    const bool ok = fseek(f, 0x18, SEEK_SET) == 0 && fread(&size, 4, 1, f) == 1 && fseek(f, size, SEEK_SET) == 0 &&
                    fread(aset, sizeof aset, 1, f) == 1 && memcmp(aset, "ASET", 4) == 0;
    fclose(f);
    if (!ok) return false;
    memcpy(&off, aset + 0x28, 8);
    const Result rc = romfsMountFromFsdev(homeipc::UI_NRO, size + off, "romfs");
    sys::log("home: romfs 0x%X", rc);
    return R_SUCCEEDED(rc);
}

static void main(void*) {
    uiTls = armGetTls();
    timeInitialize(); __libnx_init_time();
    if (mountRomfs()) {
        sys::init();
        sys::startupMark("services");
        runApp();
    }
    sys::log("home: interface thread ended");
    isDead = true;
}

bool open(const Msg& m) {
    { std::lock_guard<std::mutex> lk(mx); in.clear(); out.clear(); init = m; hasInit = true; isParked = false; }
    if (started) { ueventSignal(&wake); return !isDead; }
    ueventCreate(&wake, true);
    Result rc = threadCreate(&thread, main, nullptr, nullptr, 0x100000, 0x2C, 0);
    if (R_SUCCEEDED(rc)) rc = threadStart(&thread);
    if (R_FAILED(rc)) sys::log("home: interface thread 0x%X", rc);
    return started = R_SUCCEEDED(rc);
}
void toUi(const Msg& m) { std::lock_guard<std::mutex> lk(mx); in.push_back(m); }
void toCore(const Msg& m) { std::lock_guard<std::mutex> lk(mx); out.push_back(m); }
static bool pop(std::deque<Msg>& q, Msg& m) { std::lock_guard<std::mutex> lk(mx); if (q.empty()) return false; m = q.front(); q.pop_front(); return true; }
bool fromUi(Msg& m) { return pop(out, m); }
bool fromCore(Msg& m) { return pop(in, m); }
bool parked() { return isParked; }
bool dead() { return isDead; }
void park() { isParked = true; }
bool takeInit(Msg& m, u64 ns) {
    for (;;) {
        { std::lock_guard<std::mutex> lk(mx); if (hasInit) { m = init; hasInit = false; return true; } }
        if (R_FAILED(waitSingle(waiterForUEvent(&wake), ns))) return false;
    }
}
bool onUiThread() { return armGetTls() == uiTls.load(); }
}
