#include "bridge_saves.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

namespace bridge {
namespace {
constexpr char dir[] = "sdmc:/config/onyxshell/backups";
struct Entry { std::string path; s64 size; };
struct Job {
    u64 game;
    AccountUid user;
    bool restore;
};
Job job{};
Thread worker;
bool busy = false;
std::atomic<int> result{0};

bool enumerate(FsFileSystem& fs, const std::string& root, std::vector<Entry>& files, int depth) {
    if (depth > 24 || files.size() > 4096) return false;
    FsDir d{};
    if (R_FAILED(fsFsOpenDirectory(&fs,root.c_str(),FsDirOpenMode_ReadDirs|FsDirOpenMode_ReadFiles,&d))) return false;
    bool ok = true;
    std::vector<std::string> dirs;
    while (ok) {
        FsDirectoryEntry e{};
        s64 count = 0;
        if (R_FAILED(fsDirRead(&d,&count,1,&e))) { ok = false; break; }
        if (!count) break;
        std::string name(e.name,strnlen(e.name,sizeof(e.name)));
        std::string path = root + name;
        if (name.empty() || name=="." || name==".." || name.find('/')!=std::string::npos ||
            path.size()>=FS_MAX_PATH || files.size()+dirs.size()>=4096) { ok = false; break; }
        if (e.type==FsDirEntryType_Dir) dirs.push_back(path+"/");
        else if (e.type==FsDirEntryType_File && e.file_size>=0) files.push_back({path,e.file_size});
        else ok = false;
    }
    fsDirClose(&d);
    if (!ok) return false;
    for (auto& path : dirs) if (!enumerate(fs,path,files,depth+1)) return false;
    return true;
}

enum class Mode { Backup, Verify, Restore };
// The live filesystem supplies every path. Never create or remove entries
// from an archive. Refuse restore if the game's file layout has changed.
bool archive(FsFileSystem& fs, const std::vector<Entry>& files, const std::string& path, Mode mode) {
    const bool writing = mode == Mode::Backup;
    FILE* f = fopen(path.c_str(),writing ? "wb" : "rb");
    if (!f) return false;
    Sha256Context sha;
    sha256ContextCreate(&sha);
    auto io = [&](void* p,size_t n) {
        if ((writing ? fwrite(p,1,n,f) : fread(p,1,n,f)) != n) return false;
        sha256ContextUpdate(&sha,p,n);
        return true;
    };
    auto field = [&](const void* p, size_t n) {
        std::vector<u8> b(n);
        memcpy(b.data(),p,n);
        return io(b.data(),n) && !memcmp(b.data(),p,n);
    };
    bool ok = field("ONYXS01",8) && field(&job.game,sizeof(job.game)) && field(&job.user,sizeof(job.user));
    std::vector<u8> buf(64*1024);
    for (const auto& e : files) {
        if (!ok || !field(e.path.c_str(),e.path.size()+1) || !field(&e.size,sizeof(e.size))) { ok=false; break; }
        FsFile file{};
        if (mode != Mode::Verify && R_FAILED(fsFsOpenFile(&fs,e.path.c_str(),
            writing ? FsOpenMode_Read : FsOpenMode_Write,&file))) { ok=false; break; }
        for (s64 offset=0; ok && offset<e.size;) {
            size_t n=std::min<s64>(e.size-offset,buf.size());
            u64 read=0;
            if (writing) ok=R_SUCCEEDED(fsFileRead(&file,offset,buf.data(),n,0,&read)) && read==n;
            if (ok) ok=io(buf.data(),n);
            if (ok && mode==Mode::Restore) ok=R_SUCCEEDED(fsFileWrite(&file,offset,buf.data(),n,0));
            offset+=n;
        }
        if (mode==Mode::Restore && ok) ok=R_SUCCEEDED(fsFileFlush(&file));
        if (mode!=Mode::Verify) fsFileClose(&file);
        if (!ok) break;
    }
    u8 digest[32], stored[32];
    sha256ContextGetHash(&sha,digest);
    if (ok && writing) ok=fwrite(digest,1,32,f)==32;
    else if (ok) ok=fread(stored,1,32,f)==32 && !memcmp(stored,digest,32) && fgetc(f)==EOF && !ferror(f);
    return fclose(f)==0 && ok;
}

bool snapshot(FsFileSystem& fs, const std::vector<Entry>& files, const std::string& base) {
    const auto tmp=base+".tmp", previous=base+".previous";
    if (!archive(fs,files,tmp,Mode::Backup) || !archive(fs,files,tmp,Mode::Verify)) {
        remove(tmp.c_str()); return false;
    }
    const bool exists=access(base.c_str(),F_OK)==0;
    if (exists) {
        remove(previous.c_str());
        if (rename(base.c_str(),previous.c_str())) return false;
    }
    if (!rename(tmp.c_str(),base.c_str())) return true;
    if (exists) rename(previous.c_str(),base.c_str());
    return false;
}

void runSave(void*) {
    FsFileSystem fs{};
    Result rc=job.restore ? fsOpen_SaveData(&fs,job.game,job.user) : fsOpen_SaveDataReadOnly(&fs,job.game,job.user);
    if (R_FAILED(rc)) { result=-1; return; }
    char name[96];
    snprintf(name,sizeof(name),"/%016llx-%016llx%016llx.osv",
        (unsigned long long)job.game,(unsigned long long)job.user.uid[0],(unsigned long long)job.user.uid[1]);
    mkdir(dir,0777);
    const auto path=std::string(dir)+name;
    std::vector<Entry> files;
    bool ok=enumerate(fs,"/",files,0) && !files.empty();
    std::sort(files.begin(),files.end(),[](const auto& a,const auto& b){return a.path<b.path;});
    if (ok && job.restore) {
        ok=archive(fs,files,path,Mode::Verify) && snapshot(fs,files,path+".before-restore") &&
           archive(fs,files,path,Mode::Restore) && R_SUCCEEDED(fsFsCommit(&fs));
    } else if (ok) ok=snapshot(fs,files,path);
    fsFsClose(&fs);
    result=ok ? 1 : -1;
}
} // namespace

bool startSave(u64 game, AccountUid user, bool restore) {
    if (busy || !game || !accountUidIsValid(&user)) return false;
    job={game,user,restore};
    result=0;
    if (R_FAILED(threadCreate(&worker,runSave,nullptr,nullptr,0x40000,0x32,-2))) return false;
    if (R_FAILED(threadStart(&worker))) { threadClose(&worker); return false; }
    busy=true;
    return true;
}
bool saveBusy() { return busy; }
int finishSave(bool wait) {
    if (!busy || (!wait && !result.load())) return 0;
    threadWaitForExit(&worker);
    threadClose(&worker);
    busy=false;
    return result.load();
}
} // namespace bridge
