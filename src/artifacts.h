#pragma once

#include "core.h"
#include "sprites.h"

namespace triton {

struct Profile;

constexpr int ARTIFACT_COUNT = 32;
constexpr int ARTIFACT_SLOTS = 3;

// Everything an equipped artifact can change. The fields are additive: three
// slots stack their bonuses, and the zero value means «no effect».
struct ArtifactEffect {
    int maxHp = 0;
    int maxEnergy = 0;
    int maxOxygen = 0;
    int damage = 0;
    int meleeDamage = 0;
    int rangedDamage = 0;
    int armor = 0;
    int acidResist = 0;
    int fov = 0;
    int sonarRadius = 0;
    int harpoonRange = 0;
    int sonarCostDelta = 0;
    int sonarCooldownDelta = 0;
    int shockDamage = 0;
    int shockCooldownDelta = 0;
    int abilityPower = 0;
    int abilityCostDelta = 0;
    int abilityCooldownDelta = 0;
    int ultimatePower = 0;
    int ultimateRadius = 0;
    int ultimateCostDelta = 0;
    int ultChargePerTurn = 0;
    int ultChargeOnKill = 0;
    int ultChargeStart = 0;
    int startShield = 0;
    int startShieldTurns = 4;
    int regenEvery = 0;
    int stealthBonus = 0;
    int shieldPower = 0;
    int oxygenRefillBonus = 0;
    float critChance = 0.0f;
    float itemDropChance = 0.0f;
    float tritiumGainPct = 0.0f;
};

struct ArtifactDef {
    std::string name;
    std::string desc;
    ArtifactEffect effect;
    Color color = pal::Cyan;
};

const std::vector<ArtifactDef>& artifactDefs();

inline SpriteId artifactSpriteId(int id) {
    const int clamped = clampInt(id, 0, ARTIFACT_COUNT - 1);
    return static_cast<SpriteId>(static_cast<int>(SpriteId::Artifact0) + clamped);
}

// Sums the effects of the artifacts equipped on one shuttle.
ArtifactEffect collectArtifactEffects(const Profile& profile, int shuttleIdx);
// Drops unknown slots and duplicates so load/save can never smuggle an
// unowned or doubly equipped artifact into a dive.
void sanitizeArtifactLoadout(Profile& profile);
// Returns the id of a newly unlocked artifact, or -1 when the collection is full.
int grantRandomUnownedArtifact(Profile& profile, RNG& rng);
// Run-scoped variant: the artifact is remembered in `pending` until the diver
// successfully surfaces, then moved into the profile by commitPendingArtifacts.
int grantRandomUnownedArtifact(Profile& profile, std::array<bool, ARTIFACT_COUNT>& pending, RNG& rng);
void commitPendingArtifacts(Profile& profile, const std::array<bool, ARTIFACT_COUNT>& pending);
int countOwnedArtifacts(const Profile& profile);

}  // namespace triton
