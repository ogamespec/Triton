#pragma once

#include "core.h"
#include "sprites.h"

namespace triton {

struct Profile;

constexpr int ARTIFACT_COUNT = 32;
constexpr int ARTIFACT_SLOTS = 3;
// Levels scale the base bonuses linearly. The cap only guards the save file
// and the fusion tier from absurd values; reaching it in play is unrealistic.
constexpr int ARTIFACT_MAX_LEVEL = 99;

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

// Result of one «fuse all» operation. `destroyed` counts the fused artifacts
// that disappeared, `preserved` — the artifacts above the fused tier that
// stayed in the collection untouched.
struct ArtifactFusionResult {
    bool ok = false;
    int artifactId = -1;
    int fromLevel = 0;
    int level = 0;
    int destroyed = 0;
    int preserved = 0;
};

// Result of one random artifact drop roll. `granted` is false when the rolled
// artifact is already owned (or already pending in this dive).
struct ArtifactDrop {
    int artifactId = -1;
    bool granted = false;
};

const std::vector<ArtifactDef>& artifactDefs();

inline SpriteId artifactSpriteId(int id) {
    const int clamped = clampInt(id, 0, ARTIFACT_COUNT - 1);
    return static_cast<SpriteId>(static_cast<int>(SpriteId::Artifact0) + clamped);
}

// Sums the effects of the artifacts equipped on one shuttle.
ArtifactEffect collectArtifactEffects(const Profile& profile, int shuttleIdx);
// Level (1..ARTIFACT_MAX_LEVEL) of an owned artifact, 0 when it is not owned.
int artifactLevel(const Profile& profile, int id);
// The artifact's base bonuses scaled by its level.
ArtifactEffect scaleArtifactEffect(const ArtifactEffect& base, int level);
// Clamps levels and keeps them in sync with the owned flags.
void sanitizeArtifactLevels(Profile& profile);
// Lowest level among owned artifacts (0 when the collection is empty).
int lowestArtifactLevel(const Profile& profile);
int lowestArtifactLevelCount(const Profile& profile);
// Fusion needs the complete collection and at least one artifact below the cap.
bool canFuseArtifacts(const Profile& profile);
// Fuses every owned artifact of the lowest level into one random artifact of
// the next level. Artifacts that are already higher survive; destroyed
// artifacts are removed from the shuttle loadouts.
ArtifactFusionResult fuseArtifacts(Profile& profile, RNG& rng);
// Drops unknown slots and duplicates so load/save can never smuggle an
// unowned or doubly equipped artifact into a dive.
void sanitizeArtifactLoadout(Profile& profile);
// Uniform roll over all ARTIFACT_COUNT artifacts. A duplicate — owned already
// or pending in this dive — is lost: there is no reroll for another artifact.
ArtifactDrop rollArtifactDrop(const Profile& profile, RNG& rng);
ArtifactDrop rollArtifactDrop(const Profile& profile, const std::array<bool, ARTIFACT_COUNT>& pending, RNG& rng);
// True when every artifact is owned or already pending in this dive.
bool artifactCollectionFull(const Profile& profile, const std::array<bool, ARTIFACT_COUNT>& pending);
// Moves the artifacts found during a dive (`pending`) into the collection as
// level-1 items after a successful surfacing.
void commitPendingArtifacts(Profile& profile, const std::array<bool, ARTIFACT_COUNT>& pending);
int countOwnedArtifacts(const Profile& profile);

}  // namespace triton
