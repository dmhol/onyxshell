#pragma once
#include <string>
#include <vector>
#include <cstdint>

namespace bridge {
using Bytes = std::vector<uint8_t>;
constexpr const char* candidate = "sdmc:/config/onyxshell/bridge.part";
constexpr const char* staged = "sdmc:/config/onyxshell/onyxshell.nro.new";
bool start();
void stop();
bool active();
bool paired();
void beginPair();
std::string pairCode();
bool pairing();
bool pairedNow();
void cancelPair();
void forget();
void allow(bool value);
std::string take();
uint64_t approvalId();
void resolve(uint64_t id, const std::string& text, bool ok);
void reply(const std::string& text, bool ok = true);
void screenshot(Bytes pixels);
}
