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

// Observe only the current application when Atmosphere already has a session.
struct Observer {
    Service service{};
    GameInfo info{};
    bool open() {
        if (!sys::game::active() || !sys::serviceExists("dmnt:cht") ||
            R_FAILED(smGetService(&service,"dmnt:cht"))) return false;
        u8 present=0;
        return R_SUCCEEDED(serviceDispatchOut(&service,65000,present)) && present &&
               R_SUCCEEDED(serviceDispatchOut(&service,65002,info)) &&
               info.pid && info.title==sys::game::id();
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
    if (op!="game_info" && !watch && !op.starts_with("confirm ")) return false;
    auto reject=[](const char* msg) {bridge::reply(msg,false);return true;};
    std::string title,detail;
    const auto id=bridge::approvalId();
    std::function<void()> accept;
    if (watch || op=="game_info") {
        if (!sys::game::active()) return reject("No active application");
        Observer observer;
        const bool attached=observer.open();
        const auto& info=observer.info;
        if (!watch) {
            std::string s="{\"title_id\":\""+hex64(sys::game::id())+"\",\"application_pool\":"+pool(PhysicalMemorySystemInfo_Application);
            if (attached) {
                std::string build;
                for (auto b:info.build) { build+="0123456789ABCDEF"[b>>4]; build+="0123456789ABCDEF"[b&15]; }
                s+=",\"build_id\":\""+build+"\",\"main_bytes\":"+std::to_string(info.main.size)+",\"heap_region_bytes\":"+std::to_string(info.heap.size);
            }
            bridge::reply(s+",\"watch_available\":"+(attached?"true}":"false}"));
            return true;
        }
        if (!attached) return reject("Atmosphere is not observing this game");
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
            if (!current.open() || current.info.pid!=info.pid || current.info.title!=info.title ||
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
            if (R_FAILED(rc)) bridge::resolve(id,"Game value unavailable",false);
            else bridge::resolve(id,hex64(value).substr(16-2*width),true);
        };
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
