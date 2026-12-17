#include "save_zip.hpp"
#include <minizip/zip.h>
#include <minizip/unzip.h>
#include <algorithm>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

namespace saves {
namespace {
constexpr char root[]="sdmc:/dumps";
constexpr char extraName[]=".dbi_save_extra";
constexpr char infoName[]=".dbi_save_info.ini";
constexpr size_t block=65536;
std::string titleId(u64 id) {
    char buf[17];
    snprintf(buf,sizeof buf,"%016llX",(unsigned long long)id);
    return buf;
}
std::string gameFolder(const Profile& p) {
    std::string name;
    for (unsigned char c:p.game) {
        if ((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || (c==' ' && !name.empty()))
            name+=c;
        if (name.size()==200) break;
    }
    while (!name.empty() && name.back()==' ') name.pop_back();
    return name.empty() ? titleId(p.id) : name;
}
bool matches(const Profile& p,const FsSaveDataAttribute& a) {
    return a.application_id==p.id && a.save_data_type==FsSaveDataType_Account &&
        !a.save_data_index && !a.save_data_rank && !memcmp(&p.uid,&a.uid,sizeof p.uid);
}
bool metadata(const Profile& p,FsSaveDataExtraData& extra) {
    FsSaveDataInfoReader reader{};
    if (R_FAILED(fsOpenSaveDataInfoReader(&reader,FsSaveDataSpaceId_User))) return false;
    FsSaveDataInfo info{};
    s64 count=0;
    bool ok=false;
    while (R_SUCCEEDED(fsSaveDataInfoReaderRead(&reader,&info,1,&count)) && count==1) {
        if (info.application_id!=p.id || info.save_data_type!=FsSaveDataType_Account ||
            info.save_data_index || info.save_data_rank || memcmp(&info.uid,&p.uid,sizeof p.uid)) continue;
        ok=R_SUCCEEDED(fsReadSaveDataFileSystemExtraDataBySaveDataSpaceId(&extra,sizeof extra,
            FsSaveDataSpaceId_User,info.save_data_id)) && matches(p,extra.attr) && extra.data_size>0;
        break;
    }
    fsSaveDataInfoReaderClose(&reader);
    memset(extra.unused,0,sizeof extra.unused);
    return ok;
}
bool owner(unzFile z,const Profile& p) {
    if (unzLocateFile(z,extraName,1)!=UNZ_OK && unzLocateFile(z,"/.dbi_save_extra",1)!=UNZ_OK) return false;
    unz_file_info64 entry{};
    FsSaveDataExtraData extra{};
    if (unzGetCurrentFileInfo64(z,&entry,nullptr,0,nullptr,0,nullptr,0)!=UNZ_OK ||
        entry.uncompressed_size!=sizeof extra || unzOpenCurrentFile(z)!=UNZ_OK) return false;
    int n=unzReadCurrentFile(z,&extra,sizeof extra);
    return unzCloseCurrentFile(z)==UNZ_OK && n==sizeof extra && matches(p,extra.attr);
}
bool safe(const std::string& name) {
    if (name.empty() || name.size()+2>=FS_MAX_PATH || name.find_first_of("\\:")!=name.npos) return false;
    size_t start=0;
    for (int depth=0;depth<32;++depth) {
        auto end=name.find('/',start);
        auto part=name.substr(start,end-start);
        if (part.empty() || part=="." || part==".." || part.size()>255) return false;
        if (end==name.npos) return true;
        start=end+1;
    }
    return false;
}
bool folder(FsFileSystem* fs,const std::string& path) {
    FsDirEntryType type{};
    return R_SUCCEEDED(fsFsCreateDirectory(fs,path.c_str())) ||
        (R_SUCCEEDED(fsFsGetEntryType(fs,path.c_str(),&type)) && type==FsDirEntryType_Dir);
}

// Pass one validates every path, size, profile and CRC. Pass two stages data
// in the mounted save. Only the caller may commit the transaction.
bool unpack(unzFile z,const Profile& p,u64 capacity,FsFileSystem* destination) {
    if (!owner(z,p) || unzGoToFirstFile(z)!=UNZ_OK) return false;
    std::vector<u8> buffer(block);
    std::set<std::string> seen;
    int files=0,rc=UNZ_OK;
    while (rc==UNZ_OK) {
        char raw[FS_MAX_PATH+2]{};
        unz_file_info64 entry{};
        if (unzGetCurrentFileInfo64(z,&entry,raw,sizeof raw,nullptr,0,nullptr,0)!=UNZ_OK ||
            !entry.size_filename || entry.size_filename>=sizeof raw || strlen(raw)!=entry.size_filename ||
            (entry.flag&1) || seen.size()>=8192) return false;
        std::string name=raw+(raw[0]=='/');
        bool dir=!name.empty() && name.back()=='/';
        if (dir) name.pop_back();
        if (!safe(name) || !seen.insert(name).second) return false;
        if (name!=infoName && name!=extraName) {
            if (name==".nx_save_meta.bin" || entry.uncompressed_size>capacity || (dir && entry.uncompressed_size)) return false;
            capacity-=entry.uncompressed_size;
            std::string path="/"+name;
            if (destination) {
                for (auto i=path.find('/',1);i!=path.npos;i=path.find('/',i+1))
                    if (!folder(destination,path.substr(0,i))) return false;
                if (dir && !folder(destination,path)) return false;
            }
            if (!dir) {
                if (unzOpenCurrentFile(z)!=UNZ_OK) return false;
                FsFile file{};
                bool opened=destination && R_SUCCEEDED(fsFsCreateFile(destination,path.c_str(),entry.uncompressed_size,0)) &&
                    R_SUCCEEDED(fsFsOpenFile(destination,path.c_str(),FsOpenMode_Write,&file));
                bool ok=!destination || opened;
                u64 offset=0;
                while (ok && offset<entry.uncompressed_size) {
                    int n=unzReadCurrentFile(z,buffer.data(),std::min<u64>(block,entry.uncompressed_size-offset));
                    if (n<=0) { ok=false; break; }
                    if (opened) ok=R_SUCCEEDED(fsFileWrite(&file,offset,buffer.data(),n,0));
                    offset+=n;
                }
                if (opened) {
                    if (R_FAILED(fsFileFlush(&file))) ok=false;
                    fsFileClose(&file);
                }
                if (unzCloseCurrentFile(z)!=UNZ_OK || !ok) return false;
                ++files;
            }
        }
        rc=unzGoToNextFile(z);
    }
    return rc==UNZ_END_OF_LIST_OF_FILE && files>0;
}

bool begin(zipFile z,const char* name) {
    return zipOpenNewFileInZip(z,name,nullptr,nullptr,0,nullptr,0,nullptr,Z_DEFLATED,1)==ZIP_OK;
}
bool put(zipFile z,const char* name,const void* data,unsigned size) {
    if (!begin(z,name)) return false;
    bool ok=!size || zipWriteInFileInZip(z,data,size)==ZIP_OK;
    return zipCloseFileInZip(z)==ZIP_OK && ok;
}
bool pack(zipFile z,FsFileSystem& fs) {
    std::vector<std::string> dirs{"/"};
    std::vector<u8> buffer(block);
    int entries=0;
    while (!dirs.empty()) {
        std::string dir=dirs.back();
        dirs.pop_back();
        FsDir d{};
        if (R_FAILED(fsFsOpenDirectory(&fs,dir.c_str(),FsDirOpenMode_ReadDirs|FsDirOpenMode_ReadFiles,&d))) return false;
        bool ok=true;
        while (ok) {
            FsDirectoryEntry e{};
            s64 count=0;
            if (R_FAILED(fsDirRead(&d,&count,1,&e))) { ok=false; break; }
            if (!count) break;
            auto path=dir+e.name;
            if (++entries>8190 || !safe(path.substr(1)) || path.substr(1)==extraName ||
                path.substr(1)==infoName || path.substr(1)==".nx_save_meta.bin") { ok=false; break; }
            if (e.type==FsDirEntryType_Dir) {
                dirs.push_back(path+"/");
                ok=put(z,dirs.back().c_str(),nullptr,0);
                continue;
            }
            FsFile file{};
            if (e.file_size<0 || e.file_size>=0xffffffffLL ||
                R_FAILED(fsFsOpenFile(&fs,path.c_str(),FsOpenMode_Read,&file))) { ok=false; break; }
            ok=begin(z,path.c_str());
            for (s64 off=0;ok && off<e.file_size;) {
                u64 got=0,n=std::min<s64>(block,e.file_size-off);
                ok=R_SUCCEEDED(fsFileRead(&file,off,buffer.data(),n,0,&got)) && got==n &&
                    zipWriteInFileInZip(z,buffer.data(),n)==ZIP_OK;
                off+=n;
            }
            fsFileClose(&file);
            if (zipCloseFileInZip(z)!=ZIP_OK) ok=false;
        }
        fsDirClose(&d);
        if (!ok) return false;
    }
    return true;
}

bool backup(FsFileSystem& fs,const Profile& p,const FsSaveDataExtraData& extra) {
    time_t now=time(nullptr);
    std::string dest,stamp;
    auto base=std::string(root)+"/"+gameFolder(p);
    mkdir(root,0777);
    mkdir(base.c_str(),0777);
    for (int i=0;i<60;++i,++now) {
        tm local{};
        if (!localtime_r(&now,&local)) return false;
        char date[32],timecode[32];
        strftime(date,sizeof date,"%Y%m%d",&local);
        strftime(timecode,sizeof timecode,"%Y%m%d%H%M%S",&local);
        auto day=base+"/"+date;
        mkdir(day.c_str(),0777);
        dest=day+"/"+titleId(p.id)+"_A_"+timecode+"_0.zip";
        if (access(dest.c_str(),F_OK)==0) continue;
        strftime(date,sizeof date,"%Y-%m-%d %H:%M:%S",&local);
        stamp=date;
        break;
    }
    if (stamp.empty()) return false;
    std::string tmp=dest+".partial";
    auto z=zipOpen(tmp.c_str(),APPEND_STATUS_CREATE);
    if (!z) return false;
    std::string info="TitleId="+titleId(p.id)+"\nTitleName="+p.game+"\nBackupDate="+stamp+
        "\nAccount="+p.user+"\nSpace=User";
    bool ok=pack(z,fs) && put(z,infoName,info.data(),info.size()) && put(z,extraName,&extra,sizeof extra);
    if (zipClose(z,nullptr)!=ZIP_OK) ok=false;
    if (ok) {
        auto check=unzOpen(tmp.c_str());
        ok=check && unpack(check,p,extra.data_size,nullptr);
        if (check) unzClose(check);
    }
    if (ok && access(dest.c_str(),F_OK)!=0 && !rename(tmp.c_str(),dest.c_str())) return true;
    remove(tmp.c_str());
    return false;
}
} // namespace

std::vector<Copy> list(const Profile& p) {
    std::vector<Copy> out;
    auto prefix=titleId(p.id)+"_A_";
    auto base=std::string(root)+"/"+gameFolder(p);
    DIR* parent=opendir(base.c_str());
    if (!parent) return out;
    while (auto day=readdir(parent)) {
        if (strlen(day->d_name)!=8 || strspn(day->d_name,"0123456789")!=8) continue;
        auto folder=base+"/"+day->d_name;
        DIR* dir=opendir(folder.c_str());
        if (!dir) continue;
        while (auto entry=readdir(dir)) {
            std::string name=entry->d_name;
            if (name.size()!=39 || name.compare(0,19,prefix) || !name.ends_with("_0.zip")) continue;
            auto d=name.substr(19,14);
            if (d.find_first_not_of("0123456789")!=d.npos) continue;
            auto path=folder+"/"+name;
            auto z=unzOpen(path.c_str());
            if (!z) continue;
            if (owner(z,p)) out.push_back({path,d.substr(0,4)+"-"+d.substr(4,2)+"-"+d.substr(6,2)+
                "  "+d.substr(8,2)+":"+d.substr(10,2)+":"+d.substr(12,2)});
            unzClose(z);
        }
        closedir(dir);
    }
    closedir(parent);
    std::sort(out.begin(),out.end(),[](auto& a,auto& b){return a.date>b.date;});
    return out;
}

bool run(const Profile& p,const std::string& path) {
    FsSaveDataExtraData extra{};
    if (!p.id || !accountUidIsValid(&p.uid) || !metadata(p,extra)) return false;
    FsFileSystem fs{};
    bool restore=!path.empty();
    if (R_FAILED(restore ? fsOpen_SaveData(&fs,p.id,p.uid) : fsOpen_SaveDataReadOnly(&fs,p.id,p.uid))) return false;
    bool ok=false;
    if (!restore) ok=backup(fs,p,extra);
    else if (auto z=unzOpen(path.c_str())) {
        ok=unpack(z,p,extra.data_size,nullptr) && backup(fs,p,extra) &&
           R_SUCCEEDED(fsFsCleanDirectoryRecursively(&fs,"/")) && unpack(z,p,extra.data_size,&fs) &&
           R_SUCCEEDED(fsFsCommit(&fs));
        unzClose(z);
    }
    fsFsClose(&fs);
    return ok;
}
} // namespace saves
