#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>

namespace bridge {
enum class CopyKind { None, Upload, Download, Update };

// Progress of the current Bridge transfer. Only the bridge worker writes it.
// The shell draws nothing: the state goes to transfer.txt and onyxoverlay shows it
// (a ring button next to Settings and a transfer window).
class CopyMeter {
    using Clock = std::chrono::steady_clock;
    std::mutex mutex;
    CopyKind kind = CopyKind::None;
    std::string name;
    uint64_t total = 0, done = 0;
    uint32_t seq = 0;
    int state = 0;                          // 0 running, 1 done, 2 failed
    Clock::time_point written{};
    void publish(bool force, bool announce);    // bridge_progress.cpp
public:
    void start(CopyKind type, const std::string& path, uint64_t size) {
        std::lock_guard guard(mutex);
        name = path.substr(path.find_last_of('/') + 1);
        kind = type;
        total = size;
        done = 0;
        state = 0;
        ++seq;
        publish(true, true);
    }
    void advance(CopyKind type, uint64_t bytes) {
        std::lock_guard guard(mutex);
        if (kind != type || state) return;
        done = std::min(total, bytes);
        publish(false, false);
    }
    void finish(CopyKind type, bool ok) {
        std::lock_guard guard(mutex);
        if (kind != type || state) return;
        if (ok) done = total;
        state = ok ? 1 : 2;
        publish(true, false);
    }
    // The bridge stopped: a transfer that was still running has failed.
    void abort() {
        std::lock_guard guard(mutex);
        if (kind == CopyKind::None || state) return;
        state = 2;
        publish(true, false);
    }
    static const char* letter(CopyKind k) { return k == CopyKind::Upload ? "U" : k == CopyKind::Download ? "D" : "S"; }
};
inline CopyMeter copyMeter;
} // namespace bridge
