#pragma once

#include "core.h"
#include "data.h"

namespace triton {

struct Profile {
    int bank = 0;
    std::array<int, U_COUNT> upgrades{};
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
};

std::string defaultProfilePath();
bool loadProfile(Profile& profile, const std::string& path);
bool saveProfile(const Profile& profile, const std::string& path);
int loreUnlockedCount(const Profile& profile);
bool abyssUnlocked(const Profile& profile);

}  // namespace triton
