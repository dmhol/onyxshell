#pragma once
#include "bridge.hpp"

namespace bridge {
using Confirm = bool (*)(const std::string&, const std::string&);
Bytes fileRequest(const Bytes& data, Confirm confirm);
void abortUpload();
void expireUpload();
}
