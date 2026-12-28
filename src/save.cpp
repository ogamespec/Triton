#include "save.h"

#include <SDL3/SDL.h>

#include <fstream>
#include <sstream>

namespace triton {

namespace {

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

std::vector<int> parseIntList(const std::string& s) {
    std::vector<int> out;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, ',')) {
        item = trim(item);
        if (item.empty()) continue;
        try {
            out.push_back(std::stoi(item));
        } catch (...) {
        }
    }
    return out;
}

int parseInt(const std::string& s, int fallback = 0) {
    try {
        return std::stoi(trim(s));
    } catch (...) {
        return fallback;
    }
}

}  // namespace

std::string defaultProfilePath() {
    char* pref = SDL_GetPrefPath("Triton", "Triton");
    std::string result;
    if (pref) {
        result = std::string(pref) + "profile.txt";
        SDL_free(pref);
    } else {
        result = "profile.txt";
    }
    return result;
}

std::string defaultAbyssalWorldPath() {
    char* pref = SDL_GetPrefPath("Triton", "Triton");
    std::string result;
    if (pref) {
        result = std::string(pref) + "abyssal.dat";
        SDL_free(pref);
    } else {
        result = "abyssal.dat";
    }
    return result;
}

bool loadProfile(Profile& profile, const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(t.substr(0, eq));
        std::string val = trim(t.substr(eq + 1));
        if (key == "bank") profile.bank = std::max(0, parseInt(val, profile.bank));
        else if (key == "station")
            profile.stationIntegrity =
                clampInt(parseInt(val, STATION_INITIAL_INTEGRITY), 1, STATION_MAX_INTEGRITY);
        else if (key == "upgrades") {
            auto v = parseIntList(val);
            for (auto& row : profile.upgrades) row.fill(0);
            if (static_cast<int>(v.size()) <= U_COUNT) {
                // Legacy profile v1: one shared set of upgrades. Preserve it on
                // every shuttle so the player does not lose purchased levels.
                for (int sh = 0; sh < SHUTTLE_COUNT; ++sh) {
                    for (int i = 0; i < static_cast<int>(v.size()); ++i) {
                        profile.upgrades[static_cast<size_t>(sh)][static_cast<size_t>(i)] =
                            clampInt(v[static_cast<size_t>(i)], 0,
                                     upgradeDefs()[static_cast<size_t>(i)].maxLevel);
                    }
                }
            } else {
                for (int sh = 0; sh < SHUTTLE_COUNT; ++sh) {
                    for (int i = 0; i < U_COUNT; ++i) {
                        size_t pos = static_cast<size_t>(sh * U_COUNT + i);
                        if (pos >= v.size()) continue;
                        profile.upgrades[static_cast<size_t>(sh)][static_cast<size_t>(i)] =
                            clampInt(v[pos], 0, upgradeDefs()[static_cast<size_t>(i)].maxLevel);
                    }
                }
            }
        } else if (key == "items") {
            auto v = parseIntList(val);
            for (auto& row : profile.items) row.fill(0);
            for (int sh = 0; sh < SHUTTLE_COUNT; ++sh) {
                for (int i = 0; i < ITEM_COUNT; ++i) {
                    size_t pos = static_cast<size_t>(sh * ITEM_COUNT + i);
                    if (pos >= v.size()) continue;
                    profile.items[static_cast<size_t>(sh)][static_cast<size_t>(i)] = std::max(0, v[pos]);
                }
            }
        } else if (key == "lore") {
            profile.lore.fill(false);
            for (int v : parseIntList(val)) {
                if (v >= 0 && v < static_cast<int>(profile.lore.size())) profile.lore[static_cast<size_t>(v)] = true;
            }
        } else if (key == "bestiary") {
            profile.bestiary.fill(false);
            for (int v : parseIntList(val)) {
                if (v >= 0 && v < E_COUNT) profile.bestiary[static_cast<size_t>(v)] = true;
            }
        } else if (key == "artifacts") {
            profile.artifacts.fill(false);
            profile.artifactLevels.fill(0);
            for (int v : parseIntList(val)) {
                if (v >= 0 && v < ARTIFACT_COUNT) profile.artifacts[static_cast<size_t>(v)] = true;
            }
        } else if (key == "artifactLevels") {
            auto v = parseIntList(val);
            profile.artifactLevels.fill(0);
            for (int i = 0; i < ARTIFACT_COUNT && i < static_cast<int>(v.size()); ++i)
                profile.artifactLevels[static_cast<size_t>(i)] = std::max(0, v[static_cast<size_t>(i)]);
        } else if (key == "artifactSlots") {
            auto v = parseIntList(val);
            for (auto& row : profile.artifactSlots) row.fill(0);
            for (int sh = 0; sh < SHUTTLE_COUNT; ++sh) {
                for (int slot = 0; slot < ARTIFACT_SLOTS; ++slot) {
                    const size_t pos = static_cast<size_t>(sh * ARTIFACT_SLOTS + slot);
                    if (pos >= v.size()) continue;
                    profile.artifactSlots[static_cast<size_t>(sh)][static_cast<size_t>(slot)] = std::max(0, v[pos]);
                }
            }
        } else if (key == "achievements") {
            profile.achievements.fill(false);
            for (int v : parseIntList(val)) {
                if (v >= 0 && v < ACH_COUNT) profile.achievements[static_cast<size_t>(v)] = true;
            }
        } else if (key == "speciesKills") {
            auto v = parseIntList(val);
            profile.speciesKills.fill(0);
            for (int i = 0; i < E_COUNT && i < static_cast<int>(v.size()); ++i) {
                profile.speciesKills[static_cast<size_t>(i)] = std::max(0, v[static_cast<size_t>(i)]);
            }
        } else if (key == "bestClearedSector") {
            profile.bestClearedSector = clampInt(parseInt(val, 0), 0, 9);
        } else if (key == "abyssalSurvived") {
            profile.abyssalSurvived = parseInt(val, 0) != 0;
        } else if (key == "runs") profile.runs = std::max(0, parseInt(val, 0));
        else if (key == "deaths") profile.deaths = std::max(0, parseInt(val, 0));
        else if (key == "wins") profile.wins = std::max(0, parseInt(val, 0));
        else if (key == "extractions") profile.extractions = std::max(0, parseInt(val, 0));
        else if (key == "bestDepth") profile.bestDepth = clampInt(parseInt(val, 0), 0, 9);
        else if (key == "totalExtracted") profile.totalExtracted = std::max(0, parseInt(val, 0));
        else if (key == "endings") profile.endingsMask = std::max(0, parseInt(val, 0));
        else if (key == "lastShuttle") profile.lastShuttle = clampInt(parseInt(val, 0), 0, 4);
        else if (key == "abyssBest") profile.abyssBest = clampInt(parseInt(val, 0), 0, 999);
        else if (key == "abyssRuns") profile.abyssRuns = std::max(0, parseInt(val, 0));
        else if (key == "lavaBest") profile.lavaBest = clampInt(parseInt(val, 0), 0, 10000000);
        else if (key == "lavaRuns") profile.lavaRuns = std::max(0, parseInt(val, 0));
        else if (key == "coreBest") profile.coreBest = clampInt(parseInt(val, 0), 0, 9999);
        else if (key == "coreRuns") profile.coreRuns = std::max(0, parseInt(val, 0));
        else if (key == "abyssalBest") profile.abyssalBest = std::max(0, parseInt(val, 0));
        else if (key == "abyssalRuns") profile.abyssalRuns = std::max(0, parseInt(val, 0));
        else if (key == "abyssalLastDive") {
            try {
                profile.abyssalLastDive = static_cast<std::time_t>(
                    std::max<long long>(0, std::stoll(trim(val), nullptr, 10)));
            } catch (...) {
                profile.abyssalLastDive = 0;
            }
        } else if (key == "language") profile.language = val;
        else if (key == "story") {
            storyDeserialize(val, profile.story);
        }
    }
    storyNormalize(profile.story);
    sanitizeArtifactLevels(profile);
    sanitizeArtifactLoadout(profile);
    return true;
}

bool saveProfile(const Profile& profile, const std::string& path) {
    std::ofstream out(path, std::ios::trunc);
    if (!out) return false;
    out << "# TRITON profile v6\n";
    out << "bank=" << profile.bank << "\n";
    out << "station=" << profile.stationIntegrity << "\n";
    out << "upgrades=";
    bool firstUpgrade = true;
    for (int sh = 0; sh < SHUTTLE_COUNT; ++sh) {
        for (int i = 0; i < U_COUNT; ++i) {
            if (!firstUpgrade) out << ',';
            firstUpgrade = false;
            out << profile.upgrades[static_cast<size_t>(sh)][static_cast<size_t>(i)];
        }
    }
    out << "\n";
    out << "items=";
    bool firstItem = true;
    for (int sh = 0; sh < SHUTTLE_COUNT; ++sh) {
        for (int i = 0; i < ITEM_COUNT; ++i) {
            if (!firstItem) out << ',';
            firstItem = false;
            out << profile.items[static_cast<size_t>(sh)][static_cast<size_t>(i)];
        }
    }
    out << "\n";
    out << "lore=";
    bool first = true;
    for (int i = 0; i < static_cast<int>(profile.lore.size()); ++i) {
        if (!profile.lore[static_cast<size_t>(i)]) continue;
        if (!first) out << ',';
        first = false;
        out << i;
    }
    out << "\n";
    out << "bestiary=";
    first = true;
    for (int i = 0; i < E_COUNT; ++i) {
        if (!profile.bestiary[static_cast<size_t>(i)]) continue;
        if (!first) out << ',';
        first = false;
        out << i;
    }
    out << "\n";
    out << "artifacts=";
    first = true;
    for (int i = 0; i < ARTIFACT_COUNT; ++i) {
        if (!profile.artifacts[static_cast<size_t>(i)]) continue;
        if (!first) out << ',';
        first = false;
        out << i;
    }
    out << "\n";
    out << "artifactLevels=";
    for (int i = 0; i < ARTIFACT_COUNT; ++i) {
        if (i > 0) out << ',';
        out << profile.artifactLevels[static_cast<size_t>(i)];
    }
    out << "\n";
    out << "artifactSlots=";
    first = true;
    for (int sh = 0; sh < SHUTTLE_COUNT; ++sh) {
        for (int slot = 0; slot < ARTIFACT_SLOTS; ++slot) {
            if (!first) out << ',';
            first = false;
            out << profile.artifactSlots[static_cast<size_t>(sh)][static_cast<size_t>(slot)];
        }
    }
    out << "\n";
    out << "achievements=";
    first = true;
    for (int i = 0; i < ACH_COUNT; ++i) {
        if (!profile.achievements[static_cast<size_t>(i)]) continue;
        if (!first) out << ',';
        first = false;
        out << i;
    }
    out << "\n";
    out << "speciesKills=";
    for (int i = 0; i < E_COUNT; ++i) {
        if (i > 0) out << ',';
        out << profile.speciesKills[static_cast<size_t>(i)];
    }
    out << "\n";
    out << "bestClearedSector=" << profile.bestClearedSector << "\n";
    out << "abyssalSurvived=" << (profile.abyssalSurvived ? 1 : 0) << "\n";
    out << "runs=" << profile.runs << "\n";
    out << "deaths=" << profile.deaths << "\n";
    out << "wins=" << profile.wins << "\n";
    out << "extractions=" << profile.extractions << "\n";
    out << "bestDepth=" << profile.bestDepth << "\n";
    out << "totalExtracted=" << profile.totalExtracted << "\n";
    out << "endings=" << profile.endingsMask << "\n";
    out << "lastShuttle=" << profile.lastShuttle << "\n";
    out << "abyssBest=" << profile.abyssBest << "\n";
    out << "abyssRuns=" << profile.abyssRuns << "\n";
    out << "lavaBest=" << profile.lavaBest << "\n";
    out << "lavaRuns=" << profile.lavaRuns << "\n";
    out << "coreBest=" << profile.coreBest << "\n";
    out << "coreRuns=" << profile.coreRuns << "\n";
    out << "abyssalBest=" << profile.abyssalBest << "\n";
    out << "abyssalRuns=" << profile.abyssalRuns << "\n";
    out << "abyssalLastDive=" << static_cast<long long>(profile.abyssalLastDive) << "\n";
    if (!profile.language.empty()) out << "language=" << profile.language << "\n";
    out << "story=" << storySerialize(profile.story) << "\n";
    return static_cast<bool>(out);
}

int loreUnlockedCount(const Profile& profile) {
    int c = 0;
    for (bool b : profile.lore) c += b ? 1 : 0;
    return c;
}

int endingsUnlockedCount(const Profile& profile) {
    int c = 0;
    for (int i = 0; i < 3; ++i)
        if (profile.endingsMask & (1 << i)) ++c;
    return c;
}

bool abyssUnlocked(const Profile& profile) {
    return (profile.endingsMask & 0x7) == 0x7;
}

bool contractUnlocked(const Profile& profile, int contractId) {
    const auto& defs = contractDefs();
    if (contractId < 0 || contractId >= static_cast<int>(defs.size())) return false;
    return endingsUnlockedCount(profile) >= defs[static_cast<size_t>(contractId)].needEndings;
}

int abyssalCooldownLeft(const Profile& profile, std::time_t now) {
    if (profile.abyssalLastDive <= 0 || now <= profile.abyssalLastDive) {
        return profile.abyssalLastDive > 0 ? ABYSSAL_COOLDOWN_SECONDS : 0;
    }
    const std::time_t ready = profile.abyssalLastDive + ABYSSAL_COOLDOWN_SECONDS;
    if (now >= ready) return 0;
    return clampInt(static_cast<int>(ready - now), 0, ABYSSAL_COOLDOWN_SECONDS);
}

bool abyssalDiveReady(const Profile& profile, std::time_t now) {
    return abyssalCooldownLeft(profile, now) == 0;
}

bool shuttleUnlocked(const Profile& profile, int shuttleId) {
    const auto& defs = shuttleDefs();
    if (shuttleId < 0 || shuttleId >= static_cast<int>(defs.size())) return false;
    const ShuttleDef& def = defs[static_cast<size_t>(shuttleId)];
    switch (def.unlockKind) {
        case ShuttleUnlock::Always:
            return true;
        case ShuttleUnlock::Sector:
            return profile.bestDepth >= def.unlockValue;
        case ShuttleUnlock::Lore:
            return loreUnlockedCount(profile) >= def.unlockValue;
        case ShuttleUnlock::DivesCompleted:
            return profile.extractions + profile.wins >= def.unlockValue;
        case ShuttleUnlock::Endings:
            return endingsUnlockedCount(profile) >= def.unlockValue;
    }
    return false;
}

std::string shuttleUnlockProgressText(const Profile& profile, int shuttleId) {
    const auto& defs = shuttleDefs();
    if (shuttleId < 0 || shuttleId >= static_cast<int>(defs.size())) return {};
    const ShuttleDef& def = defs[static_cast<size_t>(shuttleId)];
    switch (def.unlockKind) {
        case ShuttleUnlock::Always:
            return tr("ДОСТУПЕН");
        case ShuttleUnlock::Sector:
            return fmt("СЕКТОР %d / %d", profile.bestDepth, def.unlockValue);
        case ShuttleUnlock::Lore:
            return fmt("ХРОНИКИ %d / %d", loreUnlockedCount(profile), def.unlockValue);
        case ShuttleUnlock::DivesCompleted:
            return fmt("ПОГРУЖЕНИЯ %d / %d", profile.extractions + profile.wins, def.unlockValue);
        case ShuttleUnlock::Endings:
            return fmt("КОНЦОВКИ %d / %d", endingsUnlockedCount(profile), def.unlockValue);
    }
    return {};
}

int clampShuttleSelection(const Profile& profile, int preferred) {
    const int count = static_cast<int>(shuttleDefs().size());
    if (preferred >= 0 && preferred < count && shuttleUnlocked(profile, preferred)) return preferred;
    if (profile.lastShuttle >= 0 && profile.lastShuttle < count && shuttleUnlocked(profile, profile.lastShuttle))
        return profile.lastShuttle;
    for (int i = 0; i < count; ++i) {
        if (shuttleUnlocked(profile, i)) return i;
    }
    return 0;
}

int totalShuttleUpgrades(const Profile& profile, int shuttleId) {
    if (shuttleId < 0 || shuttleId >= SHUTTLE_COUNT) return 0;
    int total = 0;
    for (int i = 0; i < U_COUNT; ++i) total += profile.upgrades[static_cast<size_t>(shuttleId)][static_cast<size_t>(i)];
    return total;
}

}  // namespace triton
