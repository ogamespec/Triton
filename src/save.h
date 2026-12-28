#pragma once

#include "achievements.h"
#include "artifacts.h"
#include "core.h"
#include "data.h"
#include "story.h"

#include <ctime>

namespace triton {

struct Profile {
    int bank = 0;
    int stationIntegrity = STATION_INITIAL_INTEGRITY;
    // Upgrades are bought separately for every shuttle (shuttle id, upgrade id).
    std::array<std::array<int, U_COUNT>, SHUTTLE_COUNT> upgrades{};
    // Dock stock: consumables bought for tritium, per shuttle (shuttle id,
    // item id). Unlimited purchase; during a dive the stock feeds the
    // consumable slots once the items found in the level run out.
    std::array<std::array<int, ITEM_COUNT>, SHUTTLE_COUNT> items{};
    std::array<bool, 16> lore{};
    std::array<bool, E_COUNT> bestiary{};
    // Ancient artifacts: a profile-wide collection plus three equipment slots
    // per shuttle. Slot values are 0 (empty) or artifact id + 1.
    std::array<bool, ARTIFACT_COUNT> artifacts{};
    // Level of every artifact (0 = not owned, 1..ARTIFACT_MAX_LEVEL = owned).
    // Kept in sync with `artifacts` by sanitizeArtifactLevels().
    std::array<int, ARTIFACT_COUNT> artifactLevels{};
    std::array<std::array<int, ARTIFACT_SLOTS>, SHUTTLE_COUNT> artifactSlots{};
    // Archive achievements and the cumulative statistics behind them. Old
    // profiles without these fields start with an empty achievement archive.
    std::array<bool, ACH_COUNT> achievements{};
    std::array<int, E_COUNT> speciesKills{};
    int bestClearedSector = 0;
    bool abyssalSurvived = false;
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
    // Abyssal event: best single-dive tritium haul, dive count and the epoch
    // seconds of the last dive's end (0 — the dive is available right away).
    // The persistent abyssal map itself lives in a separate abyssal.dat file.
    int abyssalBest = 0;
    int abyssalRuns = 0;
    std::time_t abyssalLastDive = 0;
    // Interface language code ("en", "de", "kk", "zh"). Empty in profile files
    // written before localization existed; the app then detects the OS locale.
    std::string language;
    // Story Mode «Глубины Трития»: threads, resources, modules, relics and
    // field notes shared by the 15 expedition events. Older profiles without
    // the `story=` line start with a fresh state (one starting Nerey ice).
    StoryState story;
};

std::string defaultProfilePath();
// Path of the persistent abyssal map file, next to the profile.
std::string defaultAbyssalWorldPath();
bool loadProfile(Profile& profile, const std::string& path);
bool saveProfile(const Profile& profile, const std::string& path);
int loreUnlockedCount(const Profile& profile);
int endingsUnlockedCount(const Profile& profile);
bool abyssUnlocked(const Profile& profile);
bool contractUnlocked(const Profile& profile, int contractId);
// Abyssal event gating: seconds left on the per-profile cooldown (0 — ready).
int abyssalCooldownLeft(const Profile& profile, std::time_t now);
bool abyssalDiveReady(const Profile& profile, std::time_t now);
bool shuttleUnlocked(const Profile& profile, int shuttleId);
std::string shuttleUnlockProgressText(const Profile& profile, int shuttleId);
int clampShuttleSelection(const Profile& profile, int preferred);
int totalShuttleUpgrades(const Profile& profile, int shuttleId);

}  // namespace triton
