#include "game_content.hpp"
#include "game_language.hpp"
#include "sys.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <sys/stat.h>
#include <cstring>

namespace sys::content {
static thread_local Result errorCode=0;
Result lastError() { return errorCode; }
namespace {
struct Record {
    NcmContentMetaKey key;
    u8 storage, pad[7];
};
static_assert(sizeof(Record)==24);
using Records=std::vector<Record>;

bool ok(Result rc,const char* op) {
    if (R_FAILED(rc) && !errorCode) errorCode=rc;
    if (R_FAILED(rc)) log("content %s: 0x%X",op,rc);
    return R_SUCCEEDED(rc);
}
struct Session {
    Service ns{};
    bool ncm=R_SUCCEEDED(ncmInitialize());
    bool ready=ok(nsGetApplicationManagerInterface(&ns),"manager");
    ~Session() { serviceClose(&ns); if (ncm) ncmExit(); }

    bool list(u64 id,Records& records) {
        if (!ready) return false;
        records.clear();
        while (records.size()<8192) {
            struct { u64 offset, id; } in{records.size(),id};
            Record page[32]{};
            s32 count=0;
            if (!ok(serviceDispatchInOut(&ns,17,in,count,
                .buffer_attrs={SfBufferAttr_Out|SfBufferAttr_HipcMapAlias},
                .buffers={{page,sizeof page}}),"list") || count<0 || count>32) return false;
            records.insert(records.end(),page,page+count);
            if (count<32) return !records.empty();
        }
        return false;
    }
    bool push(u64 id,const Records& records) {
        struct { u8 event,pad[7]; u64 id; } in{3,{},id};
        return !records.empty() && ok(serviceDispatchIn(&ns,16,in,
            .buffer_attrs={SfBufferAttr_In|SfBufferAttr_HipcMapAlias},
            .buffers={{records.data(),records.size()*sizeof(Record)}}),"update");
    }
};
struct Database {
    NcmContentMetaDatabase db{};
    NcmContentStorage store{};
    ~Database() { ncmContentStorageClose(&store); ncmContentMetaDatabaseClose(&db); }
    bool open(u8 storage) {
        return ok(ncmOpenContentMetaDatabase(&db,NcmStorageId(storage)),"open database");
    }
    bool contents(const NcmContentMetaKey& key,u64& size,std::vector<NcmContentId>* ids=nullptr) {
        size=0;
        for (int i=0;i<65536;i+=32) {
            NcmContentInfo entries[32]{};
            s32 count=0;
            if (!ok(ncmContentMetaDatabaseListContentInfo(&db,&count,entries,32,&key,i),"contents") ||
                count<0 || count>32) return false;
            for (int j=0;j<count;++j) {
                u64 bytes=0;
                ncmContentInfoSizeToU64(&entries[j],&bytes);
                size+=bytes;
                if (ids) ids->push_back(entries[j].content_id);
            }
            if (count<32) return size!=0;
        }
        return false;
    }
};
template<class A,class B> bool same(const A& a,const B& b) {
    return a.storage==b.storage && a.key.id==b.key.id && a.key.type==b.key.type &&
        a.key.version==b.key.version && a.key.install_type==b.key.install_type;
}
template<class T> bool matches(const Records& actual,const T& expected) {
    return actual.size()==expected.size() && std::is_permutation(actual.begin(),actual.end(),expected.begin(),
        [](const auto& a,const auto& b){ return same(a,b); });
}
bool writable(u8 s) { return s==NcmStorageId_SdCard || s==NcmStorageId_BuiltInUser; }
bool allowed(u64 id) { return id && id!=kKefirId && id!=kAppSlotId; }

std::string folder(u64 id) {
    char path[80];
    snprintf(path,sizeof path,"sdmc:/atmosphere/contents/%016llX",(unsigned long long)id);
    return path;
}
bool readIni(const std::string& path,std::string& data) {
    FILE* f=fopen(path.c_str(),"rb");
    if (!f) return errno==ENOENT;
    char buf[2048];
    while (data.size()<=65536) {
        size_t n=fread(buf,1,sizeof buf,f);
        data.append(buf,n);
        if (n<sizeof buf) break;
    }
    bool valid=feof(f) && !ferror(f) && data.size()<=65536 && data.find('\0')==data.npos;
    fclose(f);
    return valid;
}
} // namespace

bool setLanguage(u64 id,const std::string& code) {
    auto dir=folder(id), path=dir+"/config.ini", tmp=path+".onyx-new", bak=path+".onyx-old";
    std::string data;
    struct stat st{};
    if (stat(bak.c_str(),&st)==0 || !readIni(path,data)) return false;
    bool exists=stat(path.c_str(),&st)==0;
    if (!exists && errno!=ENOENT) return false;
    if (!exists && code.empty()) return true;
    gameini::language(data,&code);
    if (mkdir(dir.c_str(),0777) && errno!=EEXIST) return false;
    FILE* f=fopen(tmp.c_str(),"wb");
    if (!f) return false;
    bool saved=fwrite(data.data(),1,data.size(),f)==data.size();
    if (fclose(f) || !saved || (exists && rename(path.c_str(),bak.c_str()))) {
        std::remove(tmp.c_str());
        return false;
    }
    if (rename(tmp.c_str(),path.c_str())) {
        if (exists) rename(bak.c_str(),path.c_str());
        std::remove(tmp.c_str());
        return false;
    }
    if (exists) std::remove(bak.c_str());
    return true;
}

Details inspect(u64 id) {
    Details d;
    std::string ini;
    if (readIni(folder(id)+"/config.ini",ini)) d.language=gameini::language(ini);
    s64 total=0;
    nsGetStorageSize(NcmStorageId_SdCard,&total,&d.freeSD);
    nsGetStorageSize(NcmStorageId_BuiltInUser,&total,&d.freeUser);
    Session s;
    Records records;
    if (!s.list(id,records)) return d;
    for (auto storage:{NcmStorageId_GameCard,NcmStorageId_BuiltInUser,NcmStorageId_SdCard}) {
        Database db;
        bool opened=false, attempted=false;
        for (auto& r:records) if (r.storage==storage) {
            if (s.ncm && !attempted) { attempted=true; opened=db.open(storage); }
            Part p{r.key,r.storage};
            p.known=opened && db.contents(p.key,p.bytes);
            d.parts.push_back(p);
        }
    }
    std::stable_sort(d.parts.begin(),d.parts.end(),[](auto& a,auto& b){
        return a.key.type==b.key.type ? a.key.id<b.key.id : a.key.type<b.key.type;
    });
    return d;
}

Status move(u64 id,NcmStorageId target,const std::vector<Part>& expected) {
    errorCode=0;
    if (!allowed(id) || !writable(target) || !hosversionAtLeast(10,0,0)) return Status::Failed;
    Session s;
    Records records;
    if (!s.list(id,records)) return Status::Failed;
    if (!matches(records,expected)) return Status::Changed;
    u8 source=target==NcmStorageId_SdCard ? NcmStorageId_BuiltInUser : NcmStorageId_SdCard;
    if (std::none_of(records.begin(),records.end(),[&](auto& r){return r.storage==source;})) return Status::Changed;
    s64 total=0,need=0, available=0;
    if (!ok(nsEstimateSizeToMove(&source,1,target,0,id,&need),"estimate") || need<=0 ||
        !ok(nsGetStorageSize(target,&total,&available),"free")) return Status::Failed;
    if (need>available) return Status::Space;
    // RequestMoveApplicationEntity. NS owns the transfer until the completion event.
    constexpr u64 bytes=4*1024*1024;
    TransferMemory mem{};
    if (!ok(tmemCreate(&mem,bytes,Perm_None),"transfer memory")) return Status::Failed;
    NsProgressAsyncResult result{};
    Handle event=INVALID_HANDLE;
    struct { u8 storage,pad[3]; u32 flags; u64 id,size; } in{u8(target),{},0,id,bytes};
    Result rc=serviceDispatchIn(&s.ns,1310,in,
        .buffer_attrs={SfBufferAttr_In|SfBufferAttr_HipcMapAlias},.buffers={{&source,1}},
        .in_num_handles=1,.in_handles={mem.handle},
        .out_num_objects=1,.out_objects=&result.s,
        .out_handle_attrs={SfOutHandleAttr_HipcCopy},.out_handles=&event);
    if (R_SUCCEEDED(rc)) {
        eventLoadRemote(&result.event,event,false);
        rc=nsProgressAsyncResultGet(&result);
        nsProgressAsyncResultClose(&result);
    }
    tmemClose(&mem);
    ok(rc,"move");
    for (auto& r:records) if (r.storage==source) r.storage=u8(target);
    for (int attempt=0;attempt<3;++attempt) {
        if (attempt) svcSleepThread(80000000);
        Records after;
        if (!s.list(id,after) || !matches(after,records)) continue;
        Database db;
        if (!s.ncm || !db.open(target)) continue;
        bool verified=true;
        for (const auto& r:after) if (r.storage==target) {
            bool found=false;
            if (!ok(ncmContentMetaDatabaseHas(&db.db,&found,&r.key),"verify move") || !found) {
                verified=false; break;
            }
        }
        if (verified) return Status::Done;
    }
    return R_FAILED(rc) ? Status::Failed : Status::Unverified;
}

Status remove(u64 id,const Part& part) {
    errorCode=0;
    const auto& key=part.key;
    if (!allowed(id) || !writable(part.storage) || !part.known ||
        key.install_type!=NcmContentInstallType_Full ||
        (key.type!=NcmContentMetaType_Patch && key.type!=NcmContentMetaType_AddOnContent))
        return Status::Failed;
    if ((key.type==NcmContentMetaType_Patch && key.id!=(id|0x800ULL)) ||
        (key.type==NcmContentMetaType_AddOnContent && (key.id & ~0xfffULL)!=id+0x1000ULL)) return Status::Changed;
    Session s;
    Records before,keep;
    if (!s.ncm || !s.list(id,before)) return Status::Failed;
    bool base=false;
    for (auto& r:before) {
        if (same(r,part)) continue;
        if (r.key.type==NcmContentMetaType_Application && r.key.id==id) base=true;
        keep.push_back(r);
    }
    if (!base || keep.size()+1!=before.size()) return Status::Changed;
    Database db;
    std::vector<NcmContentId> ids;
    u64 bytes=0, length=0;
    if (!db.open(part.storage) || !db.contents(key,bytes,&ids) || bytes!=part.bytes ||
        !ok(ncmOpenContentStorage(&db.store,NcmStorageId(part.storage)),"open storage") ||
        !ok(ncmContentMetaDatabaseGetSize(&db.db,&length,&key),"metadata length") ||
        !length || length>8*1024*1024) return Status::Failed;
    std::vector<u8> backup(length);
    if (!ok(ncmContentMetaDatabaseGet(&db.db,&key,&length,backup.data(),backup.size()),"metadata") ||
        length!=backup.size()) return Status::Failed;

    // Keep the application record and the physical files until the new reference set is verified.
    Records check;
    if (!s.list(id,check) || !matches(check,before)) return Status::Changed;
    if (!ok(ncmContentMetaDatabaseRemove(&db.db,&key),"remove metadata")) return Status::Failed;
    bool present=true;
    bool committed=ok(ncmContentMetaDatabaseCommit(&db.db),"commit");
    if (committed) s.push(id,keep);
    if (!committed || !s.list(id,check) || !matches(check,keep) ||
        !ok(ncmContentMetaDatabaseHas(&db.db,&present,&key),"verify removal") || present) {
        bool restored=ok(ncmContentMetaDatabaseSet(&db.db,&key,backup.data(),length),"restore") &&
            ok(ncmContentMetaDatabaseCommit(&db.db),"restore commit") && s.push(id,before) &&
            s.list(id,check) && matches(check,before);
        if (!restored) log("content: record recovery required for %016lX",id);
        return restored ? Status::Failed : Status::Recovery;
    }
    ok(serviceDispatchIn(&s.ns,404,id),"invalidate control");
    bool clean=true;
    for (auto& cid:ids) {
        bool orphan=false;
        if (!ok(ncmContentMetaDatabaseLookupOrphanContent(&db.db,&orphan,&cid,1),"references")) clean=false;
        else if (orphan) {
            ok(ncmContentStorageDelete(&db.store,&cid),"delete orphan");
            bool exists=true;
            if (!ok(ncmContentStorageHas(&db.store,&exists,&cid),"verify cleanup") || exists) clean=false;
        }
    }
    return clean ? Status::Done : Status::Cleanup;
}
} // namespace sys::content
