#pragma once

#include "core.h"
#include "data.h"

namespace triton {

struct Profile {
    int bank = 0;
    int stationIntegrity = STATION_INITIAL_INTEGRITY;
    // Upgrades are bought separately for every shuttle (shuttle id, upgrade id).
    std::array<std::array<int, U_COUNT>, SHUTTLE_COUNT> upgrades{};
    std::array<bool, 16> lore{};
    std::array<bool, E_COUNT> bestiary{};
    int runs = 0;
    int deaths = 0;
    int wins = 0;
    int extractions = 0;
    int bestDepth = 0;
    int totalExtracted = 0;
    int endingsMask = 0;
    int lastShuttle = 0;
    int abyssBest = 0;   // deepest sector reached in the endless Abyss mode
    int abyssRuns = 0;
    int lavaBest = 0;    // longest survival in turns in the Lava Reefs contract
    int lavaRuns = 0;
    int coreBest = 0;    // most waves repelled in the Core Defense contract
    int coreRuns = 0;
    // Interface language code ("en", "de", "kk", "zh"). Empty in profile files
    // written before localization existed; the app then detects the OS locale.
    std::string language;
};

std::string defaultProfilePath();
bool loadProfile(Profile& profile, const std::string& path);
bool saveProfile(const Profile& profile, const std::string& path);
int loreUnlockedCount(const Profile& profile);
int endingsUnlockedCount(const Profile& profile);
bool abyssUnlocked(const Profile& profile);
bool contractUnlocked(const Profile& profile, int contractId);
bool shuttleUnlocked(const Profile& profile, int shuttleId);
std::string shuttleUnlockProgressText(const Profile& profile, int shuttleId);
int clampShuttleSelection(const Profile& profile, int preferred);
int totalShuttleUpgrades(const Profile& profile, int shuttleId);

}  // namespace triton
