#include "bridge_files.hpp"
#include "bridge_progress.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace bridge {
namespace {
constexpr size_t block = 1024*1024;
constexpr auto staging = "sdmc:/config/onyxshell/bridge-upload.part";
struct Upload {
    std::string dest;
    uint64_t size = 0, written = 0;
    bool replace = false;
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
} upload;

Bytes result(const std::string& text, bool failed = false) {
    Bytes out{uint8_t(failed)};
    out.insert(out.end(),text.begin(),text.end());
    return out;
}
Bytes fail(const char* msg) { return result(msg,true); }
bool number(const std::string& s, uint64_t& out) {
    auto end=s.data()+s.size();
    auto parsed=std::from_chars(s.data(),end,out);
    return parsed.ec==std::errc{} && parsed.ptr==end && out<=INT64_MAX;
}

bool pathOK(const std::string& s) {
    if (s=="/") return true;
    if (s.empty() || s.front()!='/' || s.size()>767 || s.back()=='/') return false;
    for (unsigned char c : s) if (c<32 || c==127 || strchr("\\:*?\"<>|",c)) return false;
    for (size_t i=1; i<s.size();) {
        size_t j=s.find('/',i);
        auto part=s.substr(i,j-i);
        if (part.empty() || part.back()=='.' || part.back()==' ') return false;
        std::transform(part.begin(),part.end(),part.begin(),[](unsigned char c){return c>='A' && c<='Z' ? c+32 : c;});
        if (part.starts_with("bridge.key") || part=="bridge-upload.part") return false;
        if (j==std::string::npos) break;
        i=j+1;
    }
    return true;
}
Bytes list(const std::string& path, uint64_t skip) {
    auto dir=opendir(path.c_str());
    if (!dir) return fail("Cannot open folder");
    std::string lines;
    int count=0;
    bool more=false;
    while (auto entry=readdir(dir)) {
        const char* name=entry->d_name;
        if (!strcmp(name,".") || !strcmp(name,"..")) continue;
        if (skip) { --skip; continue; }
        if (count++==128) {more=true;break;}
        lines+=entry->d_type==DT_DIR?"dir\t":"file\t";
        lines+=name;
        lines+='\n';
    }
    closedir(dir);
    return result((more?"more\n":"end\n")+lines);
}

Bytes readBlock(const std::string& path, uint64_t offset, size_t n) {
    FILE* f=fopen(path.c_str(),"rb");
    if (!f) return fail("Cannot read file");
    Bytes out(n+1);
    bool ok=fseeko(f,off_t(offset),SEEK_SET)==0;
    const auto got=ok?fread(out.data()+1,1,n,f):0;
    ok=ok && !ferror(f);
    fclose(f);
    if (!ok) return fail("Read failed");
    out.resize(got+1);
    return out;
}

Bytes finish() {
    const auto dest=upload.dest, old=dest+".onyx-old";
    const bool replace=upload.replace;
    struct stat staged{};
    if (stat(staging,&staged) || staged.st_size!=off_t(upload.size)) {
        abortUpload();
        return fail("Staged size mismatch");
    }
    if (replace && (access(old.c_str(),F_OK)==0 || rename(dest.c_str(),old.c_str()))) {
        abortUpload();
        return fail("Could not back up destination");
    }
    if (access(dest.c_str(),F_OK)==0 || rename(staging,dest.c_str())) {
        const bool restored=!replace || !rename(old.c_str(),dest.c_str());
        abortUpload();
        return fail(restored?"Cannot install file":"Recover destination from .onyx-old");
    }
    copyMeter.finish(CopyKind::Upload,true);
    upload={};
    if (replace && remove(old.c_str())) return result("Saved. Previous file remains at .onyx-old");
    return result("Saved");
}
}

void expireUpload() {
    if (!upload.dest.empty() && std::chrono::steady_clock::now()-upload.last>std::chrono::minutes(2)) abortUpload();
}

void abortUpload() {
    if (!upload.dest.empty()) {
        copyMeter.finish(CopyKind::Upload,false);
        remove(staging);
    }
    upload={};
}

// Authenticated packet: marker, verb, SD path and argument (NUL-terminated), then binary data.
Bytes fileRequest(const Bytes& data, Confirm confirm) {
    expireUpload();
    if (data.empty() || data.front()!=1 || data.size()>block+2048) return fail("File packet too large");
    size_t start=1;
    std::string fields[3];
    for (auto& field : fields) {
        auto it=std::find(data.begin()+start,data.end(),0);
        if (it==data.end()) return fail("Malformed file request");
        field.assign(reinterpret_cast<const char*>(data.data()+start),size_t(it-data.begin())-start);
        start=size_t(it-data.begin())+1;
    }
    const auto& [op,path,arg]=fields;
    const auto length=data.size()-start;
    if (!pathOK(path) || length>block || (length && op!="chunk")) return fail("Invalid SD path or data");
    const auto src="sdmc:"+path;
    uint64_t n=0;
    if (op=="list" && number(arg,n)) return list(src,n);
    if (op=="chunk" && number(arg,n)) {
        if (src!=upload.dest || upload.written!=n || !length || length>upload.size-n)
            return fail("Upload interrupted or wrong offset");
        FILE* f=fopen(staging,"ab");
        if (!f) { abortUpload(); return fail("Cannot append to staged file"); }
        const bool ok=!fseeko(f,0,SEEK_END) && ftello(f)==off_t(n) && fwrite(data.data()+start,1,length,f)==length;
        if (fclose(f) || !ok) { abortUpload();return fail("Write failed"); }
        upload.last=std::chrono::steady_clock::now();
        upload.written+=length;
        copyMeter.advance(CopyKind::Upload,upload.written);
        return upload.written==upload.size?finish():result(std::to_string(upload.written));
    }
    struct stat st{};
    const bool exists=stat(src.c_str(),&st)==0;
    if (op=="stat" && exists)
        return result(std::string(S_ISDIR(st.st_mode)?"dir ":"file ")+std::to_string(st.st_size)+" "+std::to_string(st.st_mtime));
    if (op=="pulled" || op=="pull_error") {
        copyMeter.finish(CopyKind::Download,op=="pulled");
        return result("OK");
    }
    if ((op=="read" || op=="pull") && exists && S_ISREG(st.st_mode)) {
        const auto sep=arg.find(',');
        uint64_t size;
        if (sep!=std::string::npos && number(arg.substr(0,sep),n) && number(arg.substr(sep+1),size) && size<=block) {
            if (op=="pull") {
                if (!n) copyMeter.start(CopyKind::Download,path,st.st_size);
                else copyMeter.advance(CopyKind::Download,n);
            }
            return readBlock(src,n,size);
        }
    }
    if (path=="/") return fail("Invalid root operation");
    if ((op=="create" || op=="replace") && number(arg,n)) {
        if (exists && (op!="replace" || !S_ISREG(st.st_mode))) return fail("Destination exists");
        if (!confirm(exists?"replace":"create",path+"\n"+arg+" B")) return fail("Not approved");
        abortUpload();
        copyMeter.start(CopyKind::Upload,path,n);
        FILE* f=fopen(staging,"wb");
        if (!f) {copyMeter.finish(CopyKind::Upload,false);return fail("Cannot stage upload");}
        upload={src,n,0,exists};
        if (fclose(f)) {abortUpload();return fail("SD write failed");}
        return n?result("Ready"):finish();
    }
    if (op=="mkdir" && !exists) {
        if (!confirm(op,path)) return fail("Not approved");
        return mkdir(src.c_str(),0777)?fail("Cannot create folder"):result("Created");
    }
    if (!exists) return fail("Not found");
    if (op=="move" && pathOK(arg) && arg!="/") {
        const auto dest="sdmc:"+arg;
        if (access(dest.c_str(),F_OK)==0) return fail("Destination exists");
        if (!confirm(op,path+"\n→ "+arg)) return fail("Not approved");
        return rename(src.c_str(),dest.c_str())?fail("Move failed"):result("Moved");
    }
    if (op=="delete") {
        if (!confirm(op,path)) return fail("Not approved");
        int rc=S_ISDIR(st.st_mode)?rmdir(src.c_str()):unlink(src.c_str());
        return rc?fail("Cannot delete file or nonempty directory"):result("Deleted");
    }
    return fail("Invalid file operation");
}
} // namespace bridge
