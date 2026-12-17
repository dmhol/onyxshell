#include "covers.hpp"
#include "cover_blur.hpp"
#include "gfx.hpp"
#include "sys.hpp"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace covers {
namespace {
struct Job { u64 key; std::vector<u8> jpg; bool blur; };
constexpr size_t kQueue = 10;      // коротка черга: після швидкого гортання не розпаковуємо те, що вже проїхало
std::thread worker;
std::mutex mx;
std::condition_variable cv;
std::deque<Job> jobs;
std::deque<Done> ready;
bool quit = false;

void loop() {
    sys::onCore(1);
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lk(mx);
            cv.wait(lk, [] { return quit || !jobs.empty(); });
            if (quit) return;
            job = std::move(jobs.front());
            jobs.pop_front();
        }
        Done d;
        d.key = job.key;
        gfx::decodeCover(job.jpg.data(), job.jpg.size(), d.w, d.h, d.px, d.tone);
        d.blur = job.blur;
        if (d.blur && !d.px.empty()) { d.px = coverblur::make(d.px.data(), d.w, d.h); d.w = coverblur::BW; d.h = coverblur::BH; }
        std::lock_guard<std::mutex> lk(mx);
        ready.push_back(std::move(d));
    }
}
} // namespace

bool request(u64 key, const std::vector<u8>& jpg, bool blur) {
    {
        std::lock_guard<std::mutex> lk(mx);
        if (jobs.size() + ready.size() >= kQueue) return false;
        jobs.push_back({ key, jpg, blur });
    }
    if (!worker.joinable()) worker = std::thread(loop);
    cv.notify_one();
    return true;
}

bool pop(Done& d) {
    std::lock_guard<std::mutex> lk(mx);
    if (ready.empty()) return false;
    d = std::move(ready.front());
    ready.pop_front();
    return true;
}

void stop() {
    { std::lock_guard<std::mutex> lk(mx); quit = true; jobs.clear(); }
    cv.notify_all();
    if (worker.joinable()) worker.join();
    ready.clear();
}
} // namespace covers
