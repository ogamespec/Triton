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
        else if (key == "upgrades") {
            auto v = parseIntList(val);
            for (int i = 0; i < U_COUNT && i < static_cast<int>(v.size()); ++i) {
                profile.upgrades[i] = clampInt(v[static_cast<size_t>(i)], 0, upgradeDefs()[static_cast<size_t>(i)].maxLevel);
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
    }
    return true;
}

bool saveProfile(const Profile& profile, const std::string& path) {
    std::ofstream out(path, std::ios::trunc);
    if (!out) return false;
    out << "# TRITON profile v1\n";
    out << "bank=" << profile.bank << "\n";
    out << "upgrades=";
    for (int i = 0; i < U_COUNT; ++i) {
        if (i) out << ',';
        out << profile.upgrades[static_cast<size_t>(i)];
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

}  // namespace triton
