#pragma once
#include <switch.h>
#include <string>
#include <vector>

namespace sys::content {
struct Part {
    NcmContentMetaKey key{};
    u8 storage=0;
    u64 bytes=0;
    bool known=false;
};
struct Details {
    std::vector<Part> parts;
    s64 freeSD=-1, freeUser=-1;
    std::string language;
};
Details inspect(u64 id);
bool setLanguage(u64 id,const std::string& code);
enum class Status { Done, Failed, Space, Changed, Cleanup, Unverified, Recovery };
Result lastError();
Status remove(u64 id,const Part& part);
Status move(u64 id,NcmStorageId target,const std::vector<Part>& expected);
}
