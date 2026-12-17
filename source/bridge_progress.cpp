#include "bridge_progress.hpp"
#include "sys.hpp"
#include <cstdio>

namespace bridge {
namespace {
constexpr auto stateFile = "sdmc:/config/onyxshell/transfer.txt";
constexpr auto stateTemp = "sdmc:/config/onyxshell/transfer.tmp";
}

// One small file, at most four times a second: "seq kind state done total" and the file name.
// It is written beside and renamed, so the overlay never reads half a line.
void CopyMeter::publish(bool force, bool announce) {
    const auto now = Clock::now();
    if (!force && now - written < std::chrono::milliseconds(250)) return;
    written = now;
    if (FILE* f = fopen(stateTemp, "w")) {
        fprintf(f, "%u %s %d %llu %llu\n%s\n", unsigned(seq), letter(kind), state,
                (unsigned long long)done, (unsigned long long)total, name.c_str());
        fclose(f);
        remove(stateFile);
        rename(stateTemp, stateFile);
    }
    if (announce) sys::showOverlayTransfer();
}
} // namespace bridge
