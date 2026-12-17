#include "music.hpp"
#include <mpg123.h>
#include <dirent.h>
#include <strings.h>
#include <vector>
#include <atomic>
#include <cstring>

namespace music {
namespace {
constexpr char root[]="sdmc:/music";
constexpr int capacity=480*64, chunk=480*4;
constexpr u64 second=48000;
using List=std::vector<std::string>;
struct Lock {
    static inline Mutex mutex{};
    Lock(){ mutexLock(&mutex); }
    ~Lock(){ mutexUnlock(&mutex); }
};
Thread worker;
UEvent wake;
bool started=false;
std::atomic<bool> active{false};
List files;
Order order;
bool failed[maxTracks]{};
bool scanning=false,limited=false,error=false;
int gain=40;
unsigned revision=0, request=0;
u64 frame=0, length=0;
float levels[48]{};
int head=0;
s16 pcm[capacity*2];
int pos=0,queued=0;

std::string name(int index) {
    if (index<0 || index>=order.count) return {};
    auto& p=files[index];
    auto start=p.rfind('/')+1;
    return p.substr(start,p.size()-start-4);
}

void collect(List& list,const std::string& dir,bool recurse,size_t& bytes,bool& full) {
    DIR* d=opendir(dir.c_str());
    if (!d) return;
    while (!full) {
        auto* ent=readdir(d);
        if (!ent) break;
        const char* base=ent->d_name;
        if (*base=='.') continue;
        if (ent->d_type==DT_DIR) {
            if (recurse) collect(list,dir+"/"+base,false,bytes,full);
            continue;
        }
        auto n=strlen(base);
        if (n<=4 || strcasecmp(base+n-4,".mp3")) continue;
        bytes+=dir.size()+1+n;
        if (list.size()>=maxTracks || bytes>65536) { full=true; break; }
        list.push_back(dir+"/"+base);
    }
    closedir(d);
}
void change(int index,bool play,u64 offset=0) {
    if (!offset) length=0;
    order.index=index;
    pos=queued=0;
    frame=offset;
    std::fill_n(levels,48,0.f);
    error=false;
    active=play && index>=0;
    ++request;
    ++revision;
    ueventSignal(&wake);
}
void refresh() {
    List fresh;
    size_t bytes=0;
    bool full=false;
    collect(fresh,root,true,bytes,full);
    std::sort(fresh.begin(),fresh.end(),[](auto& a,auto& b){
        int cmp=strcasecmp(strrchr(a.c_str(),'/'),strrchr(b.c_str(),'/'));
        return cmp ? cmp<0 : a<b;
    });
    {
        Lock lock;
        if (fresh!=files) {
            int cur=-1;
            if (order.index>=0) {
                auto it=std::find(fresh.begin(),fresh.end(),files[order.index]);
                if (it!=fresh.end()) cur=int(it-fresh.begin());
            }
            files.swap(fresh);
            order.count=int(files.size());
            order.select(cur);
            if (cur<0) change(-1,false);
        }
        std::fill_n(failed,maxTracks,false);
        scanning=false;
        limited=full;
        ++revision;
    }
}

void advance(int dir,bool automatic,bool broken=false) {
    if (broken && order.index>=0) failed[order.index]=true;
    // Skip bad streams, including a broken track in repeat-one mode.
    for (int i=0;i<2*order.count;++i) {
        int next=order.step(dir,automatic && !broken);
        if (!failed[next]) { change(next,true); return; }
        broken=true;
    }
    change(-1,false);
    error=order.count>0;
}

struct Decoder {
    mpg123_handle* handle=nullptr;
    std::string file;
    long native=0;
    int phase=0, cursor=0, count=0, status=0;
    s16 input[1152*2]{}, previous[2]{};
    bool primed=false;

    // Keep fractional source position across decoder blocks and ring buffer writes.
    int read(s16* out,size_t& bytes) {
        bytes=0;
        while (bytes<chunk*4) {
            if (cursor==count) {
                if (status!=MPG123_OK) return status;
                size_t got=0;
                status=mpg123_read(handle,input,sizeof input,&got);
                count=int(got/4);
                cursor=0;
                if (!count) return status;
            }
            auto* sample=input+cursor*2;
            if (!primed || phase>=48000) {
                previous[0]=sample[0]; previous[1]=sample[1];
                if (primed) phase-=48000;
                primed=true;
                ++cursor;
                continue;
            }
            for (int c=0;c<2;++c)
                *out++=s16((s64(previous[c])*(48000-phase)+s64(sample[c])*phase)/48000);
            phase+=native;
            bytes+=4;
        }
        return MPG123_OK;
    }
    void close() {
        if (handle) mpg123_delete(handle);
        handle=nullptr;
        file.clear();
    }
    bool open(const std::string& path,u64 offset,u64& total,u64& actual) {
        if (path!=file || !offset) {
            close();
            handle=mpg123_new(nullptr,nullptr);
            if (!handle) return false;
            if (mpg123_param(handle,MPG123_ADD_FLAGS,MPG123_QUIET|MPG123_SKIP_ID3V2|MPG123_FORCE_STEREO,0)!=0 ||
                mpg123_format_none(handle)!=0 ||
                mpg123_param(handle,MPG123_REMOVE_FLAGS,MPG123_AUTO_RESAMPLE,0)!=0) return false;
            for (long hz:{8000,11025,12000,16000,22050,24000,32000,44100,48000})
                if (mpg123_format(handle,hz,MPG123_STEREO,MPG123_ENC_SIGNED_16)!=0) return false;
            if (mpg123_open(handle,path.c_str())!=0) return false;
            long rate=0;
            int channels=0,encoding=0;
            if (mpg123_getformat(handle,&rate,&channels,&encoding)!=0 || rate<8000 || rate>48000 ||
                channels!=2 || encoding!=MPG123_ENC_SIGNED_16) return false;
            native=rate;
            file=path;
        }
        phase=cursor=count=status=0;
        primed=false;
        auto size=mpg123_length(handle);
        total=size>0 ? u64(size)*second/native : 0;
        if (offset) {
            auto result=mpg123_seek(handle,offset*native/second,SEEK_SET);
            if (result<0) return false;
            actual=u64(result)*second/native;
        }
        return true;
    }
};

// File IO, MP3 work and seeks stay off the audio and UI threads.
// The serial discards a decode completed after the user changed tracks.
void run(void*) {
    Decoder decoder;
    bool ready=false,eof=false,broken=false;
    unsigned serial=0;
    s16 buffer[chunk*2];
    for (;;) {
        bool rescan=false,wait=false,reopen=false;
        u64 offset=0;
        std::string path;
        {
            Lock lock;
            rescan=scanning && (!active || queued>=capacity*3/4 || eof);
            if (!rescan) {
                if (!active) wait=true;
                else if (serial!=request) {
                    serial=request;
                    path=files[order.index];
                    offset=frame;
                    reopen=true;
                } else if (eof && !queued) {
                    advance(1,true,broken);
                    continue;
                } else if (eof || queued>capacity-chunk) wait=true;
            }
        }
        if (rescan) { refresh(); continue; }
        if (wait) { waitSingle(waiterForUEvent(&wake),UINT64_MAX); continue; }
        if (reopen) {
            if (!ready) ready=mpg123_init()==MPG123_OK;
            u64 total=0,actual=0;
            bool ok=ready && decoder.open(path,offset,total,actual);
            if (!ok) decoder.close();
            eof=broken=false;
            Lock lock;
            if (serial!=request) continue;
            if (!ok) { advance(1,true,true); continue; }
            length=total;
            frame=actual;
            ++revision;
            continue;
        }
        size_t bytes=0;
        auto rc=decoder.read(buffer,bytes);
        Lock lock;
        if (serial!=request) continue;
        const int n=int(bytes/4), tail=(pos+queued)%capacity, first=std::min(n,capacity-tail);
        memcpy(pcm+2*tail,buffer,first*4);
        memcpy(pcm,buffer+2*first,(n-first)*4);
        queued+=n;
        broken=(rc!=MPG123_OK && rc!=MPG123_DONE) || (!n && !frame && !queued);
        eof=broken || rc==MPG123_DONE || !n;
    }
}
} // namespace

bool scan() {
    if (!started) {
        order.seed=unsigned(armGetSystemTick())|1;
        ueventCreate(&wake,true);
        if (R_FAILED(threadCreate(&worker,run,nullptr,nullptr,0x10000,0x2c,-2))) return false;
        if (R_FAILED(threadStart(&worker))) { threadClose(&worker); return false; }
        started=true;
    }
    Lock lock;
    scanning=true;
    ueventSignal(&wake);
    return true;
}

View view() {
    Lock lock;
    View v;
    v.count=order.count; v.index=order.index; v.mode=order.mode; v.volume=gain;
    v.playing=active; v.scanning=scanning; v.error=error; v.limited=limited;
    v.title=name(order.index); v.frame=frame; v.length=length;
    for (int i=0;i<48;++i) v.envelope[i]=levels[(head+i)%48];
    v.revision=revision;
    return v;
}
std::string title(int index) { Lock lock; return name(index); }
void volume(int percent) { Lock lock; gain=std::clamp(percent,0,100); }
void cycle() { Lock lock; order.cycle(); ++revision; }
void pause() { Lock lock; active=false; ++revision; }
void seek(u64 at) {
    Lock lock;
    if (order.index>=0 && length) change(order.index,active,std::min(at,length-1));
}
void toggle() {
    Lock lock;
    if (!order.count) return;
    if (order.index<0) {
        std::fill_n(failed,maxTracks,false);
        advance(1,false);
    } else {
        active=!active;
        ++revision;
        ueventSignal(&wake);
    }
}
void step(int dir) {
    Lock lock;
    if (order.count) advance(dir,false);
}
void play(int index) {
    Lock lock;
    if (index<0 || index>=order.count) return;
    failed[index]=false;
    order.select(index);
    change(index,true);
}
void mix(s16* output,int frames) {
    if (!active) return;
    Lock lock;
    if (!active || !queued) return;
    int peak=0;
    const int n=std::min(queued,frames);
    for (int i=0;i<n;++i) {
        for (int c=0;c<2;++c) {
            int sample=pcm[pos*2+c];
            peak=std::max(peak,std::abs(sample));
            int value=output[i*2+c]+sample*gain*9/1000;
            output[i*2+c]=s16(std::clamp(value,-32768,32767));
        }
        if (++pos==capacity) pos=0;
    }
    frame+=n;
    queued-=n;
    levels[head]=peak/32768.f;
    head=(head+1)%48;
    if (!queued || (queued<capacity*3/4 && queued+n>=capacity*3/4)) ueventSignal(&wake);
}
} // namespace music
