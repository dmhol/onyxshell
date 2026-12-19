#include <memory>
#include "switch.h"
#include <deque>
#include <vector>
#include <string>
#include <map>
#include <functional>
#include <algorithm>
#include <random>
#define access(p,m) (strstr(p,"want_album")?-1:(strstr(p,"exefs")?0:(strstr(p,"onyxshell.nro\0")?0:-1)))
#define remove(p) (0)
#define rename(a,b) (-1)
#define mkdir(a,b) (0)
#define fopen(a,b) ((FILE*)nullptr)
#include "core_gen.inc"
#undef remove
#undef access
u64 W_us=0; static int SEED=0;
enum Front{HOME,UI,GAME}; static const char*FN[]={"HOME","UI","GAME"};
struct Out{}; struct Bad{std::string why;};
struct World{
  Front front=HOME; bool game=false,lockOn=true,ovl=true; std::deque<u32> msgs; std::multimap<u64,std::function<void()>> q; std::vector<std::string> lg;
  // сон
  bool asleep=false; u64 sleptAt=0; int sleeps=0,wakes=0;
  // меню
  bool uiOpen=false,uiUp=false,uiReady=false,uiClosing=false,uiDone=false,uiAsleep=false,uiLock=false,uiResume=false,uiLeaving=false; int uiGen=0; std::deque<Msg> toUi,fromUi; Msg init; int uiN=0;
  // оверлей (як у overlay/source/main.cpp)
  std::map<std::string,int> ports; std::map<Handle,std::string> names; std::deque<std::string> none;
  bool on=false,plain=false,in=false,out=false,grab=false,oas=false; int n=0; float a=1; u64 at=0;
  bool locked=false; // користувач ще не розблокував після сну
  u64 blackSince=0; 
  void after(int ms,std::function<void()> f){q.emplace(W_us+u64(ms)*1000,f);}
  void L(const char*f,...){char b[300];va_list ap;va_start(ap,f);vsnprintf(b,300,f,ap);va_end(ap);char t[340];snprintf(t,340,"[%7.2f] %s",W_us/1e6,b);lg.push_back(t);}
  void knockCore(const char*n){ports[n]++;}
  void show(const char*w){L("   оверлей: %s",w);}
  void drop(){on=plain=in=out=false;n=0;a=1;}
  void ovlTick(){ if(!ovl||asleep)return; auto take=[&](const char*k){if(ports[k]>0){ports[k]--;return true;}return false;};
    auto black=[&]{grab=false;drop();on=true;show("чорне");};
    if(take("onyx:lk"))black();
    if(take("onyx:sl")){if(take("onyx:lk"))black();grab=false;if(in){in=false;a=1;}oas=true;knockCore("onyx:zz");}
    if(take("onyx:wk")&&oas){oas=false;at=W_us;if(on&&!plain){grab=true;n=0;show("блокування");}}
    if(take("onyx:cv")){if(!on||plain||out){if(!on)a=0;n=0;on=plain=in=true;out=false;at=W_us;}else{if(on&&!plain&&n>=3){drop();on=plain=true;at=W_us;}knockCore("onyx:cd");}}
    if(!oas&&on&&plain&&!in&&!out&&W_us-at>6000000){out=true;show("ніхто не взяв екран");throw Bad{"заслінка висіла 6 с"};}
    if(take("onyx:lh")&&on){grab=false;out=true;in=false;}
    if(out){a-=.08f;if(a<=0){drop();}} else if(in){a+=.12f;if(a>=1){a=1;in=false;knockCore("onyx:cd");}}
  }
  bool opaque(){return on&&!in&&!out;}
  void uiSend(u32 k,u64 a=0){Msg m;m.kind=k;m.a=a;fromUi.push_back(m);}
  void uiClose(){if(uiClosing)return;uiClosing=true;int g=uiGen;after(100,[this,g]{if(g!=uiGen)return;uiDone=true;uiUp=false;if(front==UI){front=HOME;msgs.push_back(1);}});}
  void uiTick(){ if(!uiOpen||!uiUp||asleep)return; while(!toUi.empty()&&!uiClosing){Msg m=toUi.front();toUi.pop_front(); if(m.kind==GameExited){init.a=0;continue;} if(m.kind!=AmEvent)continue; u64 e=m.a;
      if(e==1013){uiClose();break;} if(uiResume)continue;
      if(e==20&&uiAsleep){uiAsleep=false;if(lockOn){uiLock=true;uiN=0;}}   /* як App::onMessage(20): HOME у сні — те саме, що пробудження */
      else if(e==20){if(uiLock)uiPress();else if(init.a){uiResume=true;uiSend(ResumeGame);}}
      else if(e==22){if(uiAsleep)continue; uiAsleep=true; uiSend(Sleep);}   /* меню живе весь сон, як у uLaunch */
      else if(e==26){uiAsleep=false;if(lockOn){uiLock=true;uiN=0;}}} }
  void uiPress(){if(++uiN>=3){uiLock=false;locked=false;uiN=0;}}
  void press3(){ if(asleep)return; if(on&&!plain&&grab){if(++n>=3){locked=false;grab=false;knockCore("onyx:ul");show("розблоковано");}} else if(uiUp&&uiReady&&front==UI&&!on&&!uiResume){if(uiLock)uiPress();} }
  void power(){ if(asleep){ if(W_us-sleptAt<300000)return; asleep=false;wakes++;L("КНОПКА живлення: пробудження");after(50,[this]{msgs.push_back(26);});} else {L("КНОПКА живлення");msgs.push_back(22);} }
  void home(){ if(asleep)return; L("КНОПКА HOME"); if(on&&!plain&&grab){if(++n>=3){locked=false;grab=false;knockCore("onyx:ul");}} else msgs.push_back(20); }
  void launch(){ if(asleep||uiAsleep||!uiReady||front!=UI||uiLock||uiResume||init.a||on)return; L("ГРА: запуск");Msg m;m.kind=StartGame;m.a=0x1234;fromUi.push_back(m);uiResume=true;init.a=0x1234;}
  void gameDies(){ if(!game||asleep)return; L("ГРА закрилась сама");game=false;if(front==GAME){front=HOME;msgs.push_back(1);} }
  void check(){ if(asleep||W_us<2300000){blackSince=0;return;} bool nothing=front==HOME&&!on; bool leak=locked&&!on&&((front==GAME)||(front==UI&&uiReady&&!uiLock&&!uiClosing&&!uiAsleep));
    if(leak&&ovl)throw Bad{"екран видно без розблокування"};
    if(nothing){if(!blackSince)blackSince=W_us;else if(W_us-blackSince>(ovl?250000:2500000))throw Bad{"чорний екран: нема ні гри, ні меню, ні оверлея"};}else blackSince=0; }
  void step(){ W_us+=10000; while(!q.empty()&&q.begin()->first<=W_us){auto f=q.begin()->second;q.erase(q.begin());f();} ovlTick();uiTick();check(); }
};
static World*w;static u64 END;
void simLog(const char*f,va_list ap){char b[300];vsnprintf(b,300,f,ap);w->L("ядро: %s",b);}
void svcSleepThread(s64 ns){for(s64 i=0;i<std::max<s64>(1,ns/10000000);i++)w->step();if(W_us>=END)throw Out{};}
static std::vector<std::string> st_;static std::map<int,Msg> st;static int sid=1;
Result appletCreateStorage(AppletStorage*s,s64){s->id=sid++;return 0;} Result appletStorageWrite(AppletStorage*s,s64,const void*d,size_t n){if(n==sizeof(Msg))memcpy(&st[s->id],d,n);return 0;} Result appletStorageRead(AppletStorage*s,s64,void*d,size_t n){if(n==sizeof(Msg))memcpy(d,&st[s->id],n);return 0;} Result appletStorageGetSize(AppletStorage*,s64*z){*z=sizeof(Msg);return 0;} void appletStorageClose(AppletStorage*s){st.erase(s->id);}
static Handle hid_=100;
Result smRegisterService(Handle*h,SmServiceName n,bool,s32){*h=++hid_;w->names[*h]=std::string(n.name,strnlen(n.name,8));return 0;}
bool simExists(SmServiceName){return w->ovl;} Result smGetServiceOriginal(Handle*h,SmServiceName n){*h=1;w->ports[std::string(n.name,strnlen(n.name,8))]++;return 0;}
Result svcWaitSynchronizationSingle(Handle h,u64){return w->ports[w->names[h]]>0?0:1;} Result svcAcceptSession(Handle*s,Handle h){w->ports[w->names[h]]--;*s=1;return 0;}
Result setsysGetLockScreenFlag(bool*b){*b=w->lockOn;return 0;}
Result appletCreateApplication(AppletApplication*,u64){return 0;} Result appletApplicationStart(AppletApplication*){w->game=true;return 0;} void appletApplicationClose(AppletApplication*){} Result appletApplicationRequestExit(AppletApplication*){w->game=false;return 0;} bool appletApplicationCheckFinished(AppletApplication*){return !w->game;}
Result appletApplicationRequestForApplicationToGetForeground(AppletApplication*){if(!w->game)return 1;w->after(20,[]{if(w->game&&w->front!=GAME){w->front=GAME;w->msgs.push_back(2);}});return 0;}
Result appletRequestToGetForeground(){if(w->front==GAME)w->after(30,[]{if(w->front==GAME){w->front=HOME;w->msgs.push_back(1);}});return 0;}
Result appletStartSleepSequence(bool){ if(w->asleep)return 0x3E880; /* сон з меню на екрані дозволено (як uLaunch); раніше тут була заборона через зависання й мережу після вікна контролерів */ w->asleep=true;w->sleptAt=W_us;w->sleeps++;w->uiLock=w->uiLock; if(w->lockOn)w->locked=true; w->L("=== КОНСОЛЬ СПИТЬ (на екрані %s)",FN[w->front]);return 0;}
Result appletGetMessage(u32*m){if(w->asleep||w->msgs.empty())return 1;*m=w->msgs.front();w->msgs.pop_front();return 0;}
Result appletCreateLibraryApplet(AppletHolder*,AppletId,LibAppletMode){if(w->uiOpen)throw Bad{"два меню одночасно"};return 0;}
Result appletHolderPushInData(AppletHolder*,AppletStorage*s){w->init=st[s->id];return 0;}
Result appletHolderStart(AppletHolder*){ if(w->front==GAME)throw Bad{"меню стартує, поки екран у гри"}; w->uiOpen=true;w->uiUp=w->uiReady=w->uiClosing=w->uiDone=w->uiAsleep=w->uiResume=false;w->uiN=0;w->toUi.clear();w->fromUi.clear();int g=++w->uiGen; w->uiLock=(w->init.b&(FlagBoot|FlagLock))&&w->lockOn; if(w->init.b&FlagBoot)w->locked=w->lockOn;
 w->after(60,[g]{if(g!=w->uiGen||w->uiDone)return;w->uiUp=true;w->front=UI;w->msgs.push_back(2);}); w->after(120,[g]{if(g!=w->uiGen||w->uiClosing||w->uiDone)return;w->uiReady=true;w->uiSend(Ready);});return 0;}
void appletHolderClose(AppletHolder*){w->uiOpen=w->uiReady=false;w->uiGen++;} bool appletHolderCheckFinished(AppletHolder*){return w->uiDone;}
Result appletHolderPushInteractiveInData(AppletHolder*,AppletStorage*s){w->toUi.push_back(st[s->id]);return 0;}
Result appletHolderPopInteractiveOutData(AppletHolder*,AppletStorage*s){if(w->fromUi.empty())return 1;s->id=sid++;st[s->id]=w->fromUi.front();w->fromUi.pop_front();return 0;}
Result appletHolderRequestExit(AppletHolder*){w->uiClose();return 0;} Result appletHolderTerminate(AppletHolder*){w->L("меню закрито ПРИМУСОВО");w->uiDone=true;w->uiUp=false;if(w->front==UI){w->front=HOME;w->msgs.push_back(1);}return 0;}
namespace uiport {
bool open(const homeipc::Msg& m) { if (w->uiOpen) throw Bad{"меню показують, поки воно не завмерло"}; w->init = m; AppletHolder h; appletHolderStart(&h); return true; }
void toUi(const homeipc::Msg& m) { w->toUi.push_back(m); }
bool fromUi(homeipc::Msg& m) { if (w->fromUi.empty()) return false; m = w->fromUi.front(); w->fromUi.pop_front(); return true; }
bool parked() { if (!w->uiDone) return false; w->uiOpen = w->uiReady = false; w->uiGen++; return true; }
bool dead() { return false; }
}
static int run(std::function<void(World&)> script,double sec,bool verbose,const char*name){
  w=new World;W_us=1000000;END=W_us+u64(sec*1e6); script(*w); int rc=0; std::string why;
  try{coreMain();}catch(Out&){}catch(Bad&b){rc=1;why=b.why;}
  bool pend=false; if(!rc){ if(w->asleep)rc=0; else if(!w->on&&w->front==HOME){rc=1;why="скінчилось чорним екраном";} }
  if(rc||verbose){printf("\n### %s: %s (снів %d, пробуджень %d, на екрані %s)\n",name,rc?("ПОМИЛКА: "+why).c_str():"OK",w->sleeps,w->wakes,w->asleep?"спить":FN[w->front]); size_t a=rc&&!verbose&&w->lg.size()>60?w->lg.size()-60:0; for(size_t i=a;i<w->lg.size();i++)puts(w->lg[i].c_str());}
  return rc; }
#include "scen.inc"
int main(int c,char**v){ return scen(c,v); }
