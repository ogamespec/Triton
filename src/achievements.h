#pragma once

#include "core.h"

namespace triton {

struct Profile;

// The SDL archive uses the same stable ids, names, descriptions and scores as
// the browser version. The browser's chat-only "voice" achievement is omitted:
// the single-player SDL build has no station bar or chat.
enum AchievementId : int {
    ACH_FIRST_DIVE = 0,
    ACH_TRITIUM_1K,
    ACH_TRITIUM_25K,
    ACH_KILLS_100,
    ACH_KILLS_1000,
    ACH_KILL_SCORPION,
    ACH_KILL_KEEPER,
    ACH_KILL_CRYPTO,
    ACH_KILL_MAW,
    ACH_KILL_WORM,
    ACH_SECTOR9,
    ACH_ABYSSAL_BACK,
    ACH_STATION_FULL,
    ACH_LORE_8,
    ACH_LORE_ALL,
    ACH_ALL_SHUTTLES,
    ACH_ARTIFACT_FIRST,
    ACH_ARTIFACTS_8,
    ACH_ARTIFACTS_16,
    ACH_ARTIFACTS_ALL,
    ACH_ARTIFACT_TRIAD,
    ACH_COUNT
};

struct AchievementDef {
    std::string id;  // stable key shared with the web version
    std::string name;
    std::string desc;
    int score = 0;
};

const std::vector<AchievementDef>& achievementDefs();
bool achievementUnlocked(const Profile& profile, int id);
int achievementUnlockedCount(const Profile& profile);
int achievementScore(const Profile& profile);
int achievementMaxScore();

// Re-evaluates every condition against the profile. Freshly unlocked ids are
// returned in archive order; repeated calls never unlock the same entry twice.
std::vector<int> updateAchievements(Profile& profile);

}  // namespace triton
