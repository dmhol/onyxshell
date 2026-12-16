#include "app.hpp"
#include <unordered_map>

namespace ui {
namespace {
constexpr auto file = "sdmc:/config/onyxshell/collections.txt";
constexpr auto backup = "sdmc:/config/onyxshell/collections.bak";
constexpr auto staged = "sdmc:/config/onyxshell/collections.tmp";
}

std::string App::tabName(int tab) const {
    if (!tab) return T("Всі ігри");
    if (tab == 1) return "Homebrew";
    return collections[tab-2].name;
}

void App::syncSelection() {
    if (libTab < 2 || !libraryCount()) return;
    auto ref = cardAt(libTab,cursorFor(libTab));
    (ref.hb ? hi : li) = ref.index;
}

std::string App::cardKey(CardRef ref) const {
    if (ref.hb) return "N " + nros[ref.index].path;
    char id[20];
    snprintf(id,sizeof id,"G %016llX",(unsigned long long)tiles[view[lv(ref.index)]].g.id);
    return id;
}

const std::string& App::cardName(CardRef ref) const {
    return ref.hb ? nros[ref.index].name : tiles[view[lv(ref.index)]].g.name;
}

void App::loadCollections() {
    if (access(file,F_OK) != 0) rename(backup,file);
    FILE* f = fopen(file,"r");
    if (!f) return;
    char line[2048];
    while (fgets(line,sizeof line,f)) {
        line[strcspn(line,"\r\n")] = 0;
        if (!strncmp(line,"C ",2) && line[2]) collections.push_back({line+2});
        else if (!collections.empty() && (!strncmp(line,"G ",2) || !strncmp(line,"N ",2)))
            collections.back().keys.emplace_back(line);
    }
    fclose(f);
    refreshCollections();
}

bool App::saveCollections() {
    mkdir("sdmc:/config",0777);
    mkdir("sdmc:/config/onyxshell",0777);
    FILE* f = fopen(staged,"w");
    if (!f) return false;
    for (const auto& c : collections) {
        fprintf(f,"C %s\n",c.name.c_str());
        for (const auto& key : c.keys) fprintf(f,"%s\n",key.c_str());
    }
    bool ok = !ferror(f);
    if (fclose(f) || !ok) return false;
    remove(backup);
    if (access(file,F_OK)==0 && rename(file,backup)) return false;
    if (rename(staged,file)) { rename(backup,file); return false; }
    remove(backup);
    return true;
}

void App::refreshCollections() {
    libScrollTab.resize(tabCount());
    libFreeRow.assign(tabCount(),-1);
    if (collections.empty()) return;
    std::unordered_map<std::string,CardRef> all;
    for (int t=0; t<2; ++t) for (int i=0; i<countFor(t); ++i) {
        auto r = cardAt(t,i);
        all.emplace(cardKey(r),r);
    }
    for (auto& c : collections) {
        c.cards.clear();
        for (const auto& key : c.keys) {
            auto it = all.find(key);
            if (it != all.end()) c.cards.push_back(it->second);
        }
        std::sort(c.cards.begin(),c.cards.end(),[this](CardRef a, CardRef b) {
            if (cfg.sort && !a.hb && !b.hb) return a.index < b.index;
            if (cfg.sort && a.hb != b.hb) return !a.hb;
            return strcasecmp(cardName(a).c_str(),cardName(b).c_str()) < 0;
        });
        c.cursor = std::clamp(c.cursor,0,std::max(0,int(c.cards.size())-1));
    }
    syncSelection();
}

void App::nameCollection(int index, std::string key) {
    closeModal();
    std::string name = index < 0 ? "" : collections[index].name;
    if (!sys::keyboard(name,T("Назва колекції"))) return;
    name.erase(0,name.find_first_not_of(" \t"));
    name.erase(name.find_last_not_of(" \t")+1);
    if (name.empty() || name.find_first_of("\r\n") != std::string::npos) return;
    for (int t=0; t<tabCount(); ++t)
        if ((index < 0 || t != index+2) && !strcasecmp(tabName(t).c_str(),name.c_str())) {
            notify(T("Така назва вже є")); return;
        }
    if (index < 0) {
        collections.push_back({name});
        if (!key.empty()) collections.back().keys.push_back(key);
    } else name.swap(collections[index].name);
    if (!saveCollections()) {
        if (index < 0) collections.pop_back(); else name.swap(collections[index].name);
        notify(T("Не вдалося зберегти колекції")); return;
    }
    refreshCollections();
    if (index < 0) {
        setLibTab(tabCount()-1);
        if (key.empty()) editMembers();
    }
}

void App::manageCollections() {
    Modal m{T("Колекції"),"",{}};
    m.opts.push_back({T("Створити колекцію"),"",false,[this]{ nameCollection(-1); }});
    if (libTab >= 2) {
        const int idx = libTab-2;
        m.opts.push_back({T("Змінити склад"),"",false,[this]{ editMembers(); }});
        m.opts.push_back({T("Перейменувати"),"",false,[this,idx]{ nameCollection(idx); }});
        m.opts.push_back({T("Видалити колекцію"),"",true,[this,idx]{
            Modal confirm{T("Видалити лише колекцію?"),collections[idx].name,{}};
            confirm.pair = true; confirm.focus = 0;
            confirm.opts = {{T("Скасувати"),"",false,[this]{ closeModal(); }},
                {T("Видалити"),"",true,[this,idx]{
                    closeModal();
                    auto old = std::move(collections[idx]);
                    collections.erase(collections.begin()+idx);
                    if (!saveCollections()) {
                        collections.insert(collections.begin()+idx,std::move(old));
                        notify(T("Не вдалося зберегти колекції")); return;
                    }
                    libScrollTab.erase(libScrollTab.begin()+libTab);
                    libPrevTab = --libTab; libSwitch = 1; libScroll = libScrollTab[libTab];
                    libRingInit = false;
                    refreshCollections();
                }}};
            openModal(std::move(confirm));
        }});
    }
    openModal(std::move(m));
}

void App::toggleMember(int index, const std::string& key) {
    auto& keys = collections[index].keys;
    auto old = keys;
    if (!std::erase(keys,key)) keys.push_back(key);
    if (!saveCollections()) { keys.swap(old); notify(T("Не вдалося зберегти колекції")); return; }
    refreshCollections();
    libRingInit = false;
}

void App::chooseCollection(std::string key) {
    Modal m{T("Додати до колекції"),"",{}};
    m.opts.push_back({T("Нова колекція"),"",false,[this,key]{ nameCollection(-1,key); }});
    for (int i=0; i<int(collections.size()); ++i) {
        const auto& c = collections[i];
        if (std::find(c.keys.begin(),c.keys.end(),key) != c.keys.end()) continue;
        m.opts.push_back({c.name,"",false,[this,key,i]{ closeModal(); toggleMember(i,key); }});
    }
    openModal(std::move(m));
}

void App::editMembers() {
    const int index = libTab-2;
    const auto& c = collections[index];
    Modal m{c.name,"",{}};
    m.opts.push_back({T("Готово"),"",false,[this]{closeModal();}});
    for (int tab=0; tab<2; ++tab) for (int i=0; i<countFor(tab); ++i) {
        const auto r = cardAt(tab,i);
        const auto key = cardKey(r);
        const bool has = std::find(c.keys.begin(),c.keys.end(),key) != c.keys.end();
        m.opts.push_back({cardName(r),has ? T("Додано") : "",false,[this,index,key] {
            toggleMember(index,key);
            const auto& keys = collections[index].keys;
            modal.opts[mi].hint = std::find(keys.begin(),keys.end(),key) != keys.end() ? T("Додано") : "";
        }});
    }
    openModal(std::move(m));
}
} // namespace ui
