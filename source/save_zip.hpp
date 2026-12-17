#pragma once
#include <switch.h>
#include <string>
#include <vector>

namespace saves {
struct Profile { u64 id; AccountUid uid; std::string game, user; };
struct Copy { std::string path, date; };
std::vector<Copy> list(const Profile& profile);
bool run(const Profile& profile,const std::string& restorePath);
}
