#include "app.hpp"
#include "bridge.hpp"
#include <charconv>
#include <malloc.h>

namespace ui {
namespace {
struct Region { u64 base, size; };
struct GameInfo {
    u64 pid, title;
    Region main, heap, alias, addressSpace;
    u8 build[32];
};
static_assert(sizeof(GameInfo)==0x70);

// The dmnt session is shared. Remember only a PID we attached and verified.
u64 ownedPid=0;

std::string ipcError(const char* step,Result rc) {
    if (!rc) return step;
    char code[16];
    snprintf(code,sizeof code," 0x%08X",unsigned(rc));
    return std::string(step)+code;
}

struct Observer {
    Service service{};
    GameInfo info{};
    std::string state;
    bool failed(const char* step,Result rc=0) {
        state=ipcError(step,rc);
        return false;
    }
    bool inspect() {
        info={};
        u8 present=0;
        Result rc=serviceDispatchOut(&service,65000,present);
        if (R_FAILED(rc)) return failed("dmnt_status_failed",rc);
        if (!present) { ownedPid=0; return failed("not_attached"); }
        rc=serviceDispatchOut(&service,65002,info);
        if (R_FAILED(rc)) return failed("dmnt_metadata_failed",rc);
        if (!info.pid) return failed("missing_pid");
        if (ownedPid!=info.pid) ownedPid=0;
        if (info.title!=sys::game::id()) return failed("title_mismatch");
        state=ownedPid ? "attached_by_bridge" : "attached_externally";
        return true;
    }
    bool open() {
        if (!sys::game::active()) return failed("no_game");
        bool registered=false;
        Result rc=sys::checkService("dmnt:cht",registered);
        if (R_FAILED(rc)) return failed("service_check_failed",rc);
        if (!registered) return failed("dmnt_unavailable");
        rc=smGetService(&service,"dmnt:cht");
        if (R_FAILED(rc)) return failed("dmnt_open_failed",rc);
        return inspect();
    }
    bool change(bool attach,u64 expectedTitle,u64 expectedPid) {
        if (!sys::game::active() || sys::game::id()!=expectedTitle) return failed("game_changed");
        bool connected=open();
        if (attach) {
            if (connected) return true;
            if (state!="not_attached") return false;
            Result rc=serviceDispatch(&service,65003);
            if (R_FAILED(rc)) return failed("attach_failed",rc);
            if (!inspect()) return false;
            ownedPid=info.pid;
            state="attached_by_bridge";
            return true;
        }
        if (!connected) return state=="not_attached";
        if (!ownedPid || info.pid!=expectedPid || ownedPid!=expectedPid) return failed("session_changed");
        Result rc=serviceDispatch(&service,65006);
        if (R_FAILED(rc)) return failed("detach_failed",rc);
        ownedPid=0;
        if (inspect()) return failed("still_attached");
        return state=="not_attached";
    }
    ~Observer() { if (serviceIsActive(&service)) serviceClose(&service); }
};
std::string hex64(u64 value) {
    char b[17];
    snprintf(b,sizeof b,"%016llX",(unsigned long long)value);
    return b;
}
std::string pool(PhysicalMemorySystemInfo id) {
    u64 used=0,total=0;
    if (!envIsSyscallHinted(0x6f) || R_FAILED(svcGetSystemInfo(&used,SystemInfoType_UsedPhysicalMemorySize,INVALID_HANDLE,id)) ||
        R_FAILED(svcGetSystemInfo(&total,SystemInfoType_TotalPhysicalMemorySize,INVALID_HANDLE,id))) return "null";
    return "{\"used_bytes\":"+std::to_string(used)+",\"total_bytes\":"+std::to_string(total)+"}";
}
}

bool App::bridgeDiagnostics(const std::string& op) {
    if (op=="ram" || op=="clear_cache") {
        const bool clear=op=="clear_cache";
        const auto before=mallinfo();
        size_t textures=0, decoded=0, jpeg=0;
        auto inspect=[&](Image& img) {
            if (!img) return;
            ++textures;
            decoded+=size_t(img.w)*img.h*4;
            if (clear) freeImage(img);
        };
        for (auto& t:tiles) {
            jpeg+=t.g.iconJpg.size();
            inspect(t.icon);
            if (clear) t.tried=false;
        }
        for (auto& n:nros) jpeg+=n.iconJpg.size();
        for (auto& image:nroIcon) inspect(image);
        if (clear) {
            std::fill(nroTried.begin(),nroTried.end(),0);
            std::fill(libFreeRow.begin(),libFreeRow.end(),-1);
        }
        const auto after=mallinfo();
        u64 used=0,limit=0;
        svcGetInfo(&used,InfoType_UsedMemorySize,CUR_PROCESS_HANDLE,0);
        svcGetInfo(&limit,InfoType_TotalMemorySize,CUR_PROCESS_HANDLE,0);
        std::string text="{\"process_bytes\":"+std::to_string(used)+",\"process_limit_bytes\":"+std::to_string(limit)+
            ",\"heap_before_bytes\":"+std::to_string(before.uordblks)+",\"heap_bytes\":"+std::to_string(after.uordblks)+
            ",\"heap_free_bytes\":"+std::to_string(after.fordblks)+",\"icon_jpeg_bytes\":"+std::to_string(jpeg)+
            ",\"textures_before\":"+std::to_string(textures)+",\"estimated_rgba_before_bytes\":"+std::to_string(decoded)+
            ",\"evicted\":"+std::to_string(clear?textures:0)+",\"application_pool\":"+pool(PhysicalMemorySystemInfo_Application)+
            ",\"applet_pool\":"+pool(PhysicalMemorySystemInfo_Applet)+",\"system_pool\":"+pool(PhysicalMemorySystemInfo_System)+"}";
        bridge::reply(text);
        return true;
    }
    if (op=="files_ready") { bridge::reply("OK"); return true; }
    const bool watch=op.starts_with("watch ");
    const bool attach=op=="game_attach", detach=op=="game_detach";
    if (op!="game_info" && !attach && !detach && !watch && !op.starts_with("confirm ")) return false;
    auto reject=[](const char* msg) {bridge::reply(msg,false);return true;};
    std::string title,detail;
    const auto id=bridge::approvalId();
    std::function<void()> accept;
    if (attach || detach || watch || op=="game_info") {
        if (!sys::game::active()) return reject("No active application");
        Observer observer;
        const bool attached=observer.open();
        const auto& info=observer.info;
        if (op=="game_info") {
            std::string s="{\"title_id\":\""+hex64(sys::game::id())+"\",\"application_pool\":"+pool(PhysicalMemorySystemInfo_Application);
            if (attached) {
                std::string build;
                for (auto b:info.build) { build+="0123456789ABCDEF"[b>>4]; build+="0123456789ABCDEF"[b&15]; }
                s+=",\"build_id\":\""+build+"\",\"main_bytes\":"+std::to_string(info.main.size)+",\"heap_region_bytes\":"+std::to_string(info.heap.size);
            }
            s+=",\"observer\":\""+observer.state+"\"";
            bridge::reply(s+",\"watch_available\":"+(attached?"true}":"false}"));
            return true;
        }
        if (attach || detach) {
            if ((attach && attached) || (detach && observer.state=="not_attached")) {
                bridge::reply(observer.state);
                return true;
            }
            if (!attached && observer.state!="not_attached") return reject(observer.state.c_str());
            if (detach && !ownedPid) return reject("Session was opened outside this Bridge instance");
            const u64 game=sys::game::id(), pid=info.pid;
            title=attach ? T("Підключитися до гри?") : T("Відключитися від гри?");
            detail=nameOf(game)+"\n"+hex64(game)+"\n"+(attach ?
                T("Atmosphère може активувати чити з SD-карти.") : T("Це зупинить спостереження й активні чити."));
            accept=[id,attach,game,pid] {
                Observer current;
                const bool ok=current.change(attach,game,pid);
                bridge::resolve(id,current.state,ok);
            };
        } else {
            if (!attached) return reject(observer.state.c_str());
            const bool heap=op.starts_with("watch heap ");
            if ((!heap && !op.starts_with("watch main ")) || op.size()!=29 || op[27]!=' ') return reject("Invalid watch");
            const u64 width=op[28]-'0';
            u64 offset=0;
            const char* p=op.data()+11;
            auto parsed=std::from_chars(p,p+16,offset,16);
            const auto region=heap?info.heap:info.main;
            if (parsed.ec!=std::errc{} || parsed.ptr!=p+16 || (width!=1 && width!=2 && width!=4 && width!=8) ||
                width>region.size || offset>region.size-width || region.base>UINT64_MAX-region.size) return reject("Outside game region");
            title=T("Прочитати значення з RAM гри?");
            detail=hex64(info.title)+"\n"+(heap?"heap":"main")+" + 0x"+hex64(offset)+" · "+std::to_string(width)+" B";
            accept=[id,info,region,heap,offset,width] {
                Observer current;
                if (!current.open()) { bridge::resolve(id,current.state,false); return; }
                if (current.info.pid!=info.pid || current.info.title!=info.title ||
                    memcmp(current.info.build,info.build,sizeof info.build)) {
                    bridge::resolve(id,"Game changed",false);return;
                }
                auto now=heap?current.info.heap:current.info.main;
                if (region.base!=now.base || region.size!=now.size) {bridge::resolve(id,"Region changed",false);return;}
                u64 value=0;
                const struct {u64 location, count;} query{region.base+offset,width};
                const Result rc=serviceDispatchIn(&current.service,65102,query,
                    .buffer_attrs={SfBufferAttr_HipcMapAlias|SfBufferAttr_Out},
                    .buffers={{&value,size_t(width)}});
                if (R_FAILED(rc)) bridge::resolve(id,ipcError("read_failed",rc),false);
                else bridge::resolve(id,hex64(value).substr(16-2*width),true);
            };
        }
    } else {
        auto split=op.find(' ',8);
        if (split==std::string::npos) return reject("Invalid confirmation");
        const auto action=op.substr(8,split-8);
        detail=op.substr(split+1);
        if (action=="delete") title=T("Видалити з SD-карти?");
        else if (action=="move") title=T("Перемістити на SD-карті?");
        else if (action=="mkdir") title=T("Створити папку?");
        else if (action=="replace") title=T("Перезаписати файл?");
        else if (action=="create") title=T("Створити файл?");
        else return reject("Unknown action");
        accept=[id]{bridge::resolve(id,"OK",true);};
    }
    if (!id) return reject("Expired");
    Modal m{title,"Onyx Bridge",{}};
    m.addLines(detail);
    if (m.fileLines.size()>18) return reject("Path too long for confirmation");
    m.pair=true; m.focus=0; m.promptId=bridgePrompt=id;
    m.opts={{T("Скасувати"),"",false,[this]{closeModal();}},
            {T("Дозволити"),"",false,[this,id,accept]{
                closeModal();
                if (id==bridge::approvalId()) accept();
            }}};
    openModal(std::move(m));
    return true;
}
} // namespace ui
