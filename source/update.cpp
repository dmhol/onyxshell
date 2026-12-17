#include "update.hpp"
#include "net.hpp"
#include "sys.hpp"
#include "version.hpp"
#include <switch.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

// Перевірка оновлень: раз на добу, коли є інтернет, питаємо GitHub про останній реліз onyxshell.
// HTTPS — системною службою ssl: (сертифікати консолі), без власних TLS-бібліотек. Нічого не завантажуємо й не ставимо.
namespace update {
namespace {
constexpr auto stateFile = "sdmc:/config/onyxshell/update.txt";   // "<час останньої перевірки> <остання версія>"
constexpr auto host = "api.github.com";
constexpr auto path = "/repos/dmhol/onyxshell/releases/latest";
constexpr long kDay = 24 * 60 * 60;

Mutex mx;
std::string latest;                 // найновіша відома версія з GitHub (порожньо — не знаємо)
Thread worker;
bool live = false;                  // потік створено (треба дочекатись і закрити)
volatile bool quit = false;
volatile State state = Idle;

// "1.0.207" або "v1.0.207" → порівняння по числах
int compare(const std::string& a, const std::string& b) {
    unsigned x[3] = {}, y[3] = {};
    sscanf(a.c_str() + (a[0] == 'v'), "%u.%u.%u", &x[0], &x[1], &x[2]);
    sscanf(b.c_str() + (b[0] == 'v'), "%u.%u.%u", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}

void save(long when, const std::string& tag) {
    if (FILE* f = fopen(stateFile, "w")) { fprintf(f, "%ld %s\n", when, tag.c_str()); fclose(f); }
}

// GET через TLS; повертає тіло відповіді або порожньо. status — код HTTP (0 — не вдалося)
std::string fetch(int& status) {
    status = 0;
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, "443", &hints, &res) != 0 || !res) return "";
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    const bool connected = fd >= 0 && connect(fd, res->ai_addr, res->ai_addrlen) == 0;
    freeaddrinfo(res);
    if (!connected) { if (fd >= 0) close(fd); return ""; }

    std::string body;
    SslContext ctx{}; SslConnection conn{};
    if (R_SUCCEEDED(sslInitialize(1))) {
        if (R_SUCCEEDED(sslCreateContext(&ctx, SslVersion_Auto))) {
            if (R_SUCCEEDED(sslContextCreateConnection(&ctx, &conn))) {
                const int out = socketSslConnectionSetSocketDescriptor(&conn, fd);   // сокет тепер у служби ssl
                const bool handed = out >= 0 || errno == ENOENT;
                if (handed) fd = out;
                u32 n = 0, certs = 0;
                if (handed && R_SUCCEEDED(sslConnectionSetHostName(&conn, host, strlen(host) + 1))
                    && R_SUCCEEDED(sslConnectionDoHandshake(&conn, &n, &certs, nullptr, 0))) {
                    std::string req = std::string("GET ") + path + " HTTP/1.1\r\nHost: " + host +
                        "\r\nUser-Agent: onyxshell/" NXS_VERSION "\r\nAccept: application/vnd.github+json\r\nConnection: close\r\n\r\n";
                    if (R_SUCCEEDED(sslConnectionWrite(&conn, req.data(), req.size(), &n))) {
                        std::string raw;
                        char buf[4096];
                        while (raw.size() < 256 * 1024 && R_SUCCEEDED(sslConnectionRead(&conn, buf, sizeof buf, &n)) && n > 0) raw.append(buf, n);
                        sscanf(raw.c_str(), "HTTP/1.%*d %d", &status);
                        const auto sep = raw.find("\r\n\r\n");
                        if (sep != std::string::npos) body = raw.substr(sep + 4);
                    }
                }
                if (fd >= 0) { close(fd); fd = -1; }
                sslConnectionClose(&conn);
            }
            sslContextClose(&ctx);
        }
        sslExit();
    }
    if (fd >= 0) close(fd);
    return body;
}

// "tag_name": "v1.0.207" — без розбору всього JSON; тіло може бути chunked, але тег — один короткий рядок
std::string tagOf(const std::string& body) {
    const auto k = body.find("\"tag_name\"");
    if (k == std::string::npos) return "";
    const auto q1 = body.find('"', body.find(':', k) + 1);
    const auto q2 = q1 == std::string::npos ? q1 : body.find('"', q1 + 1);
    if (q2 == std::string::npos || q2 - q1 > 32) return "";
    return body.substr(q1 + 1, q2 - q1 - 1);
}

void run(void* arg) {
    const bool manual = arg != nullptr;
    // після старту інтернет може з'явитися не одразу: чекаємо до 10 хвилин; ручна перевірка — не чекає
    for (int i = 0; i < 600 && !manual && !quit && !sys::net().connected; i++) svcSleepThread(1'000'000'000ULL);
    State result = Failed;
    if (!quit && sys::net().connected && net::up()) {
        int status = 0;
        const std::string body = fetch(status);
        net::down();
        std::string tag = status == 200 ? tagOf(body) : "";
        sys::log("update check: HTTP %d, latest %s", status, tag.empty() ? "-" : tag.c_str());
        if (status == 200 || status == 404) {                  // 404 — релізів ще нема
            if (!tag.empty() && tag[0] == 'v') tag.erase(0, 1);
            save(long(time(nullptr)), tag.empty() ? "-" : tag);
            mutexLock(&mx); latest = tag; mutexUnlock(&mx);
            result = !tag.empty() && compare(tag, NXS_VERSION) > 0 ? Available : Latest;
        }
    }
    state = result;
}

void spawn(bool manual) {
    if (state == Checking) return;
    if (live) { threadWaitForExit(&worker); threadClose(&worker); live = false; }
    state = Checking;
    if (R_SUCCEEDED(threadCreate(&worker, run, manual ? (void*)1 : nullptr, nullptr, 0x10000, 0x3B, -2))) {
        if (R_SUCCEEDED(threadStart(&worker))) { live = true; return; }
        threadClose(&worker);
    }
    state = Failed;
}
}

void start() {
    static bool once = false;
    if (once) return;
    once = true;
    long when = 0; char tag[40] = {};
    if (FILE* f = fopen(stateFile, "r")) { if (fscanf(f, "%ld %39s", &when, tag) < 1) when = 0; fclose(f); }
    if (tag[0] && strcmp(tag, "-") != 0) latest = tag;
    const long now = long(time(nullptr));
    if (now > when && now - when < kDay) return;          // уже перевіряли сьогодні
    spawn(false);
}

void checkNow() { spawn(true); }

State status() { return state; }

void stop() {
    if (!live) return;
    quit = true;
    threadWaitForExit(&worker);
    threadClose(&worker);
    live = false;
}

std::string available() {
    mutexLock(&mx);
    const std::string v = latest;
    mutexUnlock(&mx);
    return !v.empty() && compare(v, NXS_VERSION) > 0 ? v : "";
}
}
