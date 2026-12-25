#include "achievements.h"

#include "artifacts.h"
#include "data.h"
#include "save.h"

#include <algorithm>

namespace triton {

namespace {

bool conditionSatisfied(const Profile& p, int id, long long kills, int unlockedShuttles,
                        int ownedArtifacts, int maxEquipped, int lore) {
    switch (id) {
        case ACH_FIRST_DIVE:
            return static_cast<long long>(p.extractions) + p.wins >= 1;
        case ACH_TRITIUM_1K:
            return p.totalExtracted >= 1000;
        case ACH_TRITIUM_25K:
            return p.totalExtracted >= 25000;
        case ACH_KILLS_100:
            return kills >= 100;
        case ACH_KILLS_1000:
            return kills >= 1000;
        case ACH_KILL_SCORPION:
            return p.speciesKills[E_SCORPION] >= 1;
        case ACH_KILL_KEEPER:
            return p.speciesKills[E_KEEPER] >= 1;
        case ACH_KILL_CRYPTO:
            return p.speciesKills[E_CRYPTO] >= 1;
        case ACH_KILL_MAW:
            return p.speciesKills[E_MAW] >= 1;
        case ACH_KILL_WORM:
            return p.speciesKills[E_ABYSSMAW] >= 1;
        case ACH_SECTOR9:
            return p.bestClearedSector >= 9;
        case ACH_ABYSSAL_BACK:
            return p.abyssalSurvived;
        case ACH_STATION_FULL:
            return p.stationIntegrity >= STATION_MAX_INTEGRITY;
        case ACH_LORE_8:
            return lore >= 8;
        case ACH_LORE_ALL:
            return lore >= static_cast<int>(loreDefs().size());
        case ACH_ALL_SHUTTLES:
            return unlockedShuttles >= static_cast<int>(shuttleDefs().size());
        case ACH_ARTIFACT_FIRST:
            return ownedArtifacts >= 1;
        case ACH_ARTIFACTS_8:
            return ownedArtifacts >= 8;
        case ACH_ARTIFACTS_16:
            return ownedArtifacts >= 16;
        case ACH_ARTIFACTS_ALL:
            return ownedArtifacts >= ARTIFACT_COUNT;
        case ACH_ARTIFACT_TRIAD:
            return maxEquipped >= ARTIFACT_SLOTS;
        default:
            return false;
    }
}

}  // namespace

const std::vector<AchievementDef>& achievementDefs() {
    static const std::vector<AchievementDef> base = {
        {"first_dive", "Первый вдох", "Завершить первый заплыв", 10},
        {"tritium_1k", "Тритиевая лихорадка", "Собрать 1 000 трития за всё время", 10},
        {"tritium_25k", "Промышленник", "Собрать 25 000 трития за всё время", 25},
        {"kills_100", "Охотник", "Уничтожить 100 особей фауны", 10},
        {"kills_1000", "Гроза глубин", "Уничтожить 1 000 особей фауны", 25},
        {"kill_scorpion", "Молчание шёпота", "Уничтожить Шепчущую скорпену", 15},
        {"kill_keeper", "Страж пал", "Уничтожить Стража руин", 15},
        {"kill_crypto", "Взлом хранителя", "Уничтожить Криптохранителя", 20},
        {"kill_maw", "Тихий конец", "Уничтожить Пожирателя Глубин", 30},
        {"kill_worm", "Хозяин равнины", "Уничтожить Абиссального Червя", 40},
        {"sector9", "Сердце Тритона", "Успешно завершить заплыв в Сектор 09", 30},
        {"abyssal_back", "Из пустоши", "Живым вернуться из Абиссали", 25},
        {"station_full", "Каллисто-II держится", "Восстановить станцию до 100% целостности", 20},
        {"lore_8", "Архивариус", "Открыть 8 хроник И’Тарров", 15},
        {"lore_all", "Вся правда", "Открыть все 16 хроник И’Тарров", 30},
        {"all_shuttles", "Коллекционер корпусов", "Открыть все пять челноков", 25},
        {"artifact_first", "Эхо Древних", "Найти первый древний артефакт", 10},
        {"artifacts_8", "Собиратель реликвий", "Собрать 8 древних артефактов", 15},
        {"artifacts_16", "Хранитель наследия", "Собрать 16 древних артефактов", 25},
        {"artifacts_all", "Наследие И’Тарров", "Собрать все 32 древних артефакта", 50},
        {"artifact_triad", "Три в контуре", "Экипировать три артефакта на один челнок", 15},
    };
    static std::vector<AchievementDef> cache;
    static unsigned cacheRevision = 0;
    if (cacheRevision != i18nRevision() || cache.size() != base.size()) {
        cache = base;
        for (AchievementDef& def : cache) {
            def.name = tr(def.name);
            def.desc = tr(def.desc);
        }
        cacheRevision = i18nRevision();
    }
    return cache;
}

bool achievementUnlocked(const Profile& profile, int id) {
    return id >= 0 && id < ACH_COUNT && profile.achievements[static_cast<size_t>(id)];
}

int achievementUnlockedCount(const Profile& profile) {
    int count = 0;
    for (bool unlocked : profile.achievements) count += unlocked ? 1 : 0;
    return count;
}

int achievementScore(const Profile& profile) {
    const auto& defs = achievementDefs();
    int score = 0;
    for (int i = 0; i < ACH_COUNT; ++i) {
        if (profile.achievements[static_cast<size_t>(i)]) score += defs[static_cast<size_t>(i)].score;
    }
    return score;
}

int achievementMaxScore() {
    int score = 0;
    for (const AchievementDef& def : achievementDefs()) score += def.score;
    return score;
}

std::vector<int> updateAchievements(Profile& profile) {
    long long totalKills = 0;
    for (int kills : profile.speciesKills) totalKills += std::max(0, kills);

    int unlockedShuttles = 0;
    for (int i = 0; i < SHUTTLE_COUNT; ++i) {
        if (shuttleUnlocked(profile, i)) ++unlockedShuttles;
    }

    const int ownedArtifacts = countOwnedArtifacts(profile);
    int maxEquipped = 0;
    for (const auto& slots : profile.artifactSlots) {
        int equipped = 0;
        for (int stored : slots) equipped += stored > 0 ? 1 : 0;
        maxEquipped = std::max(maxEquipped, equipped);
    }

    const int lore = loreUnlockedCount(profile);
    const auto& defs = achievementDefs();
    std::vector<int> newly;
    for (int i = 0; i < ACH_COUNT && i < static_cast<int>(defs.size()); ++i) {
        bool& unlocked = profile.achievements[static_cast<size_t>(i)];
        if (unlocked) continue;
        if (!conditionSatisfied(profile, i, totalKills, unlockedShuttles, ownedArtifacts, maxEquipped, lore))
            continue;
        unlocked = true;
        newly.push_back(i);
    }
    return newly;
}

}  // namespace triton
