#pragma once
#include <switch.h>
#include <atomic>
#include <set>
#include <string>
#include <vector>

namespace saves {
struct Profile { u64 id; AccountUid uid; std::string game, user; };
struct Copy { std::string path, date; };
std::vector<Copy> list(const Profile& profile);
bool run(const Profile& profile,const std::string& restorePath);

// Копія без вікон. stop обриває її за один блок: гра не відкриє збереження, поки воно відкрите тут.
enum class Made { Copied, Unchanged, NoSave, Space, Stopped, Failed };
// keepDays > 0 — автокопія: після вдалої прибирає свої зайві; 0 — на прохання користувача
Made copy(const Profile& profile,int keepDays,const std::atomic<bool>& stop);

// Усі копії збережень на SD-карті: свої, Kefir Hub і DBI
enum class Source { Onyx, KefirAuto, Other, Dbi };
struct Found {
    u64 game=0, size=0;
    char type=0;                       // A — профілю, D — консолі, решту див. saveindex::parseName
    AccountUid user{};                 // нулі — у файлі немає даних про збереження, відновити не можна
    std::string path, date, folder;    // date — РРРРММДДггххсс, folder — назва гри з теки
    Source source=Source::Other;
    bool automatic=false, broken=false;
};
std::vector<Found> all(const std::atomic<bool>& stop);
bool removeCopy(const std::string& path);

std::set<u64> due();                   // ігри, які запускали, а копії ще не зроблено
void setDue(u64 game,bool on);
bool excluded(u64 game);
void setExcluded(u64 game,bool on);
}
