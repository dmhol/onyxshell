#include "sys.hpp"
#include <cstdio>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstring>

namespace sys {
namespace {
constexpr char dir[]="sdmc:/atmosphere/contents/05A79C42B6E82000";
static_assert(kAppSlotId==0x05A79C42B6E82000ULL);
const std::string exefs=std::string(dir)+"/exefs.nsp";
const std::string cfg="sdmc:/switch/hbl32/next/05a79c42b6e82000.cfg";
const std::string marker="sdmc:/config/onyxshell/box32.owner";

bool absent(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(),&st)<0 && errno==ENOENT;
}
bool readSmall(const std::string& path,std::string& data) {
    FILE* f=fopen(path.c_str(),"rb");
    if (!f) return false;
    data.resize(65537);
    size_t n=fread(data.data(),1,data.size(),f);
    bool ok=n && n<data.size() && !ferror(f);
    fclose(f);
    data.resize(n);
    return ok;
}
bool publish(const std::string& path,const std::string& data) {
    auto tmp=path+".onyx-tmp";
    int fd=open(tmp.c_str(),O_WRONLY|O_CREAT|O_EXCL,0644);
    if (fd<0) return false;
    bool ok=write(fd,data.data(),data.size())==ssize_t(data.size());
    if (close(fd)) ok=false;
    std::string check;
    if (ok && readSmall(tmp,check) && check==data && absent(path) &&
        !rename(tmp.c_str(),path.c_str())) return true;
    remove(tmp.c_str());
    return false;
}
std::string hash(const std::string& data) {
    std::string digest(32,0);
    sha256CalculateHash(digest.data(),data.data(),data.size());
    return digest;
}
bool cleanup() {
    if (absent(marker)) return true;
    std::string owner;
    if (!readSmall(marker,owner) || owner.size()!=64) return false;
    auto clear=[&](const std::string& path,size_t offset) {
        if (absent(path)) return true;
        std::string data;
        return readSmall(path,data) && hash(data)==owner.substr(offset,32) && !remove(path.c_str());
    };
    return clear(exefs,0) && clear(cfg,32) && !remove(marker.c_str());
}
}

bool arm32(const std::string& path) {
    FILE* f=fopen(path.c_str(),"rb");
    if (!f) return false;
    unsigned char header[20]{};
    bool ok=fread(header,1,sizeof header,f)==sizeof header;
    fclose(f);
    return ok && header[3]==0xea && !memcmp(header+16,"NRO0",4);
}

bool prepareBox(const std::string& path) {
    if (!cleanup()) return false;
    if (path.empty()) return true;
    if (!absent(exefs) || !absent(std::string(dir)+"/exefs")) return false;
    if (!arm32(path)) return true;
    std::string image;
    if (!readSmall("romfs:/onyx32.bin",image) || !absent(cfg) || !absent(exefs+".off")) return false;
    for (auto d:{dir,"sdmc:/switch/hbl32","sdmc:/switch/hbl32/next"})
        if (mkdir(d,0777) && errno!=EEXIST) return false;
    auto request=path+"\n\""+path+"\"\nhome\n";
    if (!publish(marker,hash(image)+hash(request))) return false;
    if (publish(cfg,request) && publish(exefs,image)) return true;
    cleanup();
    return false;
}
} // namespace sys
