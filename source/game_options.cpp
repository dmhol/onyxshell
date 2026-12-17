#include "app.hpp"
#include <cstring>

namespace ui {
namespace {
using namespace sys::content;
constexpr auto sd=NcmStorageId_SdCard, user=NcmStorageId_BuiltInUser, card=NcmStorageId_GameCard;
constexpr const char* codes[]={"en-US","en-GB","ja","fr","de","es-419","es","it","nl","fr-CA","pt","ru","ko","zh-Hant","zh-Hans","pt-BR"};
std::string languageLabel(const std::string& code) {
    if (code.empty()) return T("Системна");
    u64 value=0;
    memcpy(&value,code.data(),std::min(sizeof value,code.size()));
    return sys::languageName(value);
}
const char* device(u8 storage) {
    return storage==card ? T("Картридж") : storage==sd ? T("SD-карта") : T("Пам'ять консолі");
}
bool busy(u64 id) { return sys::game::active() && sys::game::id()==id; }
}

void App::showGamePanel(const Tile& tile,Modal m) {
    int section=zone==ZModal && modal.gamePanel ? panel.section : 0;
    panel={};
    const auto& g=tile.g;
    panel.id=g.id;
    panel.protectedTitle=isKefirForwarder(g) || g.id==sys::kAppSlotId;
    panel.languages=g.languages;
    panel.version=g.version;
    panel.actions=std::move(m.opts);
    for (int i=0;i<libraryCount();++i) {
        auto ref=cardAt(libTab,i);
        if (ref.hb) continue;
        if (ref.index==li) panel.index=panel.count;
        ++panel.count;
    }
    panel.details=inspect(g.id);
    u64 total=0;
    bool known=!panel.details.parts.empty();
    int devices=0;
    for (auto& p:panel.details.parts) {
        total+=p.bytes;
        known&=p.known;
        devices|=1<<p.storage;
    }
    if (known) panel.size=spaceLabel(total);
    for (auto d:{card,sd,user}) if (devices&(1<<d)) {
        if (!panel.location.empty()) panel.location+=" + ";
        panel.location+=d==user ? T("Консоль") : device(d);
    }
    m.title=g.name;
    m.gamePanel=true;
    openModal(std::move(m));
    gameSection(section);
}

void App::gameSection(int section) {
    panel.section=section;
    modalScroll=0;
    modalScrollSnap=true;
    mi=0;
    auto& opts=modal.opts;
    opts.clear();
    auto& d=panel.details;
    panel.language=languageLabel(d.language);
    if (section==0) {
        for (auto p:d.parts) {
            const bool base=p.key.type==NcmContentMetaType_Application;
            const bool patch=p.key.type==NcmContentMetaType_Patch;
            const bool dlc=p.key.type==NcmContentMetaType_AddOnContent;
            std::string label=base ? T("Базова гра") : patch ? T("Оновлення") : dlc ? "DLC" : T("Дані гри");
            if (patch && !panel.version.empty()) label+=" "+panel.version;
            if (dlc || p.key.type==NcmContentMetaType_DataPatch) label+=" "+std::to_string(p.key.id&0xfff);
            std::string hint=device(p.storage);
            if (p.known) hint+=" · "+spaceLabel(p.bytes);
            Opt o{label,hint};
            if (!panel.protectedTitle && p.storage!=card) {
                if (base && !tiles[view[lv(li)]].g.onCard && p.key.id==panel.id) {
                    o.fn=[this]{ confirmDelete(lv(li)); };
                } else if ((patch || dlc) && p.known && p.key.install_type==NcmContentInstallType_Full) {
                    o.hint+=" · "+std::string(T("Видалити"));
                    o.danger=true;
                    o.fn=[this,p,label] {
                        confirmPart(i18n::fmt("Видалити «%s»?",label.c_str()),
                            T("Базова гра й збереження залишаться."),NcmStorageId_None,p);
                    };
                }
            }
            opts.push_back(std::move(o));
        }
        if (opts.empty()) opts.push_back({T("Не вдалося прочитати склад гри")});
    } else if (section==1) {
        for (auto dest:{sd,user}) {
            auto available=dest==sd ? d.freeSD : d.freeUser;
            bool here=false, source=false;
            for (auto& p:d.parts) {
                here|=p.storage==dest;
                source|=p.storage==(dest==sd ? user : sd);
            }
            Opt o{device(dest),available<0 ? T("Недоступно") :
                i18n::fmt("Вільно %s",spaceLabel(available).c_str())};
            if (here && !source) o.hint=T("Зараз тут");
            if (source && available>=0 && !panel.protectedTitle) o.fn=[this,dest] {
                confirmPart(T("Перенести гру?"),i18n::fmt("Місце призначення — %s. Не виймай SD-карту.",device(dest)),dest);
            };
            opts.push_back(std::move(o));
        }
    } else if (section==2) {
        auto add=[&](std::string code) {
            bool chosen=strcasecmp(code.c_str(),d.language.c_str())==0;
            if (chosen) mi=int(opts.size());
            opts.push_back({languageLabel(code),chosen ? T("Вибрано") : "",false,[this,code]{
                if (panel.details.language==code) return;
                if (!setLanguage(panel.id,code)) { notify(T("Не вдалося зберегти мову")); return; }
                panel.details.language=code;
                gameSection(2);
                notify(T("Мова зміниться під час наступного запуску"));
            }});
        };
        add("");
        for (int i=0;i<16;++i)
            if (!panel.languages || (panel.languages&(1u<<i)) || !strcasecmp(d.language.c_str(),codes[i])) add(codes[i]);
    } else {
        opts=panel.actions;
        if (!panel.protectedTitle && !users.empty()) {
            auto pos=std::find_if(opts.begin(),opts.end(),[](auto& o){return o.danger;});
            opts.insert(pos,Opt{T("Збереження"),"",false,[this]{chooseSaves();}});
        }
    }
}

void App::gamePanelPress(u64 k) {
    if (k&(HidNpadButton_L|HidNpadButton_R)) {
        if (panel.count<2) return;
        int& pos=cursorFor(libTab);
        const int n=libraryCount();
        do { pos=(pos+n+((k&HidNpadButton_L) ? -1 : 1))%n; } while (cardAt(libTab,pos).hb);
        syncSelection();
        libraryOptions();
        return;
    }
    if (k&HidNpadButton_B) {
        snd::play(snd::Back);
        if (panel.right) panel.right=false; else closeModal();
        return;
    }
    int dir=(k&HidNpadButton_AnyUp) ? -1 : (k&HidNpadButton_AnyDown) ? 1 : 0;
    if (!panel.right) {
        if (dir) gameSection(std::clamp(panel.section+dir,0,3));
        if (k&(HidNpadButton_A|HidNpadButton_AnyRight)) panel.right=true;
        return;
    }
    if (k&HidNpadButton_AnyLeft) { panel.right=false; return; }
    if (modal.opts.empty()) return;
    mi=std::clamp(mi+dir,0,int(modal.opts.size())-1);
    if (k&HidNpadButton_A) {
        if (modal.opts[mi].fn) { pressFx("opt"+std::to_string(mi)); later(modal.opts[mi].fn,.1f); }
        else snd::play(snd::Limit);
    }
}

void App::cancelPart() {
    int section=panel.section;
    libraryOptions();
    gameSection(section);
    panel.right=true;
}

void App::confirmPart(const std::string& title,const std::string& sub,NcmStorageId target,Part part) {
    if (busy(panel.id)) { notify(T("Спочатку закрий гру")); return; }
    bool moving=target!=NcmStorageId_None;
    Modal m;
    m.title=title;
    m.sub=ellipsize(modal.title,15,Regular,360)+" · "+sub;
    m.pair=true;
    m.partConfirm=true;
    m.focus=0;
    m.opts={{T("Скасувати"),"",false,[this]{ cancelPart(); }},
        {moving ? T("Перенести") : T("Видалити"),"",!moving,[this,moving,target,part]{
            if (busy(panel.id) || contentWorker.joinable()) { notify(T("Спочатку закрий гру")); return; }
            Modal wait;
            wait.title=moving ? T("Перенесення гри…") : T("Видалення…");
            wait.sub=T("Не вимикай консоль і не виймай SD-карту.");
            openModal(std::move(wait));
            contentWorker=std::thread([this,moving,target,part,id=panel.id,expected=panel.details.parts]{
                contentResult=moving ? sys::content::move(id,target,expected) : sys::content::remove(id,part);
                contentError=sys::content::lastError();
                contentReady=true;
            });
        }}};
    openModal(std::move(m));
}

void App::chooseSaves() {
    if (busy(panel.id)) { notify(T("Спочатку закрий гру")); return; }
    auto pick=[this](int i) {
        if (i<0 || i>=int(users.size()) || tiles[view[lv(li)]].g.id!=panel.id) { closeModal(); return; }
        saveProfile={panel.id,users[i].uid,tiles[view[lv(li)]].g.name,users[i].name};
        saveJob(SaveAction::List);
    };
    if (users.size()==1) pick(0);
    else { openPeople(pick,false); modal.title=T("Вибери профіль"); }
}

void App::saveJob(SaveAction action,std::string path) {
    if (busy(saveProfile.id) || contentWorker.joinable()) { notify(T("Спочатку закрий гру")); return; }
    saveAction=action;
    Modal wait;
    wait.title=T("Обробка збереження…");
    wait.sub=saveProfile.user;
    openModal(std::move(wait));
    contentWorker=std::thread([this,action,path] {
        if (action==SaveAction::List) saveCopies=saves::list(saveProfile);
        else contentResult=saves::run(saveProfile,path) ? Status::Done : Status::Failed;
        contentReady=true;
    });
}

void App::saveList() {
    Modal m;
    m.title=T("Збереження");
    m.sub=saveProfile.game+" · "+saveProfile.user;
    m.opts.push_back({T("Створити резервну копію"),"",false,[this]{saveJob(SaveAction::Backup);}});
    for (auto& copy:saveCopies) {
        m.opts.push_back({copy.date,T("Відновити"),false,[this,copy] {
            Modal ask;
            ask.title=T("Замінити збереження резервною копією?");
            ask.sub=saveProfile.game+" · "+saveProfile.user+" · "+copy.date+" · "+T("Поточний прогрес спершу буде збережено окремо.");
            ask.pair=true; ask.focus=0;
            ask.opts={{T("Скасувати"),"",false,[this]{saveList();}},
                {T("Відновити"),"",true,[this,copy]{saveJob(SaveAction::Restore,copy.path);}}};
            openModal(std::move(ask));
        }});
    }
    openModal(std::move(m));
}

void App::finishContent() {
    contentWorker.join();
    contentReady=false;
    if (saveAction!=SaveAction::None) {
        auto action=saveAction;
        saveAction=SaveAction::None;
        if (action==SaveAction::List && zone==ZModal) { saveList(); return; }
        if (zone==ZModal) closeModal();
        if (action!=SaveAction::List)
            notify(contentResult!=Status::Done ? T("Помилка збереження") :
                action==SaveAction::Restore ? T("Збереження відновлено") : T("Резервну копію створено"));
        return;
    }
    invalidateSizes();
    for (auto& t:tiles) if (t.g.id==panel.id) t.g.recordTime=~u64(0);
    rescanIn=.2f;
    if (zone==ZModal) closeModal();
    switch (contentResult) {
        case Status::Done: notify(panel.section==1 ? T("Гру перенесено") : T("Компонент видалено")); break;
        case Status::Space: notify(T("Недостатньо вільного місця")); break;
        case Status::Changed: notify(T("Склад гри змінився. Спробуй ще раз.")); break;
        case Status::Cleanup: notify(T("Компонент видалено, але частина файлів залишилась")); break;
        case Status::Recovery: notify(T("Не вдалося відновити запис гри")); break;
        case Status::Unverified: notify(sys::operationError("Перенесення не підтверджено",contentError)); break;
        default: notify(sys::operationError(panel.section==1 ? "Помилка перенесення гри" :
                                           "Помилка видалення компонента",contentError)); break;
    }
}

void App::drawGamePanel(float a) {
    hits.clear();
    hintHits.clear();
    fillRect(0,0,1280,720,rgb(0,Uint8(a*189)));
    hits.push_back({{0,0,1280,720},HShade,0,0});
    nvgSave(vg);
    float scale=.97f+.03f*a;
    nvgTranslate(vg,640,360+14*(1-a));
    nvgScale(vg,scale,scale);
    nvgTranslate(vg,-640,-360);
    nvgGlobalAlpha(vg,a);
    fillRound(64,82,1152,556,R_L,rgb(0x2f2f2f));
    hits.push_back({{64,82,1152,556},HBlock,0,0});
    textMid(ellipsize(modal.title,27,Semi,panel.count>1 ? 830 : 1080),27,Semi,98,120,INK);
    if (panel.count>1) {
        auto bumper=[&](float x,int dir) {
            nvgBeginPath(vg);
            nvgRoundedRectVarying(vg,x,107,40,26,6,6,10,10);
            nvgFillColor(vg,nvgRGBA(255,255,255,222));
            nvgFill(vg);
            textCentered(dir<0 ? "L":"R",16,Semi,x+20,120,rgb(0x161b21));
            hits.push_back({{x-6,96,52,48},HGameCycle,dir,0});
        };
        auto counter=std::to_string(panel.index+1)+" / "+std::to_string(panel.count);
        float width=textWidth(counter,16,Medium);
        bumper(1074-width,-1);
        textMid(counter,16,Medium,1128-width/2,120,INK2,Center);
        bumper(1142,1);
    }
    float cx=98;
    auto chip=[&](std::string label) {
        if (label.empty()) return;
        float w=textWidth(label,15,Medium)+28;
        fillRound(cx,152,w,34,17,rgb(0x3c3c3c));
        textMid(label,15,Medium,cx+14,169,INK2);
        cx+=w+10;
    };
    if (!panel.version.empty()) chip("v"+panel.version);
    chip(panel.size);
    chip(panel.location);
    fillRect(98,208,1084,1,rgb(0x414141));
    fillRect(432,230,1,374,rgb(0x414141));
    constexpr float top=230,height=56,step=66,visible=5*step-10;
    auto focus=[&](float x,float y,float w) {
        shimmerStroke(1,x-5,y-5,w+10,height+10,[&]{
            nvgRoundedRect(vg,x-3,y-3,w+6,height+6,R_S+3);
        });
    };
    const char* names[]={T("Склад"),T("Пам’ять"),T("Мова"),T("Дії")};
    std::string hints[]={panel.details.parts.empty() ? "" : std::to_string(panel.details.parts.size()),
                         panel.location,panel.language,""};
    for (int i=0;i<4;++i) {
        float y=top+i*step;
        bool current=i==panel.section;
        if (current) fillRound(98,y,320,height,R_S,rgb(0x424242));
        textMid(names[i],18,Medium,118,y+28,current ? INK : INK2);
        textMid(ellipsize(hints[i],15,Regular,180),15,Regular,398,y+28,INK2,Right);
        if (current && !panel.right) focus(98,y,320);
        hits.push_back({{98,y,320,height},HGameSection,i,0});
    }
    int n=int(modal.opts.size());
    float limit=std::max(0.f,(n-5)*step);
    choiceSwipe.area={446,top,736,visible};
    choiceSwipe.limit=limit;
    if (drag==DSettingsList && dragMoved && zone==ZModal) {
        panel.right=true;
        modalScroll=std::clamp(modalScroll,0.f,limit);
        while (mi+1<n && mi*step<modalScroll) ++mi;
        while (mi>0 && mi*step+height>modalScroll+visible) --mi;
    } else {
        float want=std::clamp(modalScroll,mi*step+height-visible,mi*step);
        modalScroll=std::clamp(modalScrollSnap ? want : modalScroll+(want-modalScroll)*.32f,0.f,limit);
        modalScrollSnap=false;
    }
    scissor(438,top-7,752,visible+14);
    for (int i=0;i<n;++i) {
        float y=top+i*step-modalScroll;
        if (y+height<top || y>top+visible) continue;
        auto& o=modal.opts[i];
        bool active=panel.right && mi==i;
        float pad=(1-pressScale("opt"+std::to_string(i)))*100;
        fillRound(446+pad,y,736-2*pad,height,R_S,rgb(active ? 0x464646 : 0x383838));
        auto color=o.danger ? rgb(0xf09a8f) : o.fn ? INK : INK2;
        textMid(o.label,18,Medium,468,y+28,color,Left,670-textWidth(o.hint,15,Regular));
        textMid(o.hint,15,Regular,1160,y+28,o.danger ? color : INK2,Right);
        if (active) focus(446,y,736);
        if (y+28>=top && y+28<=top+visible) hits.push_back({{446,y,736,height},HOpt,i,0});
    }
    resetScissor();
    if (limit>0) {
        float h=std::max(22.f,visible*visible/(visible+limit));
        fillRound(1195,top+(visible-h)*modalScroll/limit,4,h,2,rgb(0xffffff,95));
    }
    nvgRestore(vg);
}
} // namespace ui
