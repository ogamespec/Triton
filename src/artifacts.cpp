#include "artifacts.h"

#include "save.h"

namespace triton {

namespace {

void addEffect(ArtifactEffect& total, const ArtifactEffect& e) {
    total.maxHp += e.maxHp;
    total.maxEnergy += e.maxEnergy;
    total.maxOxygen += e.maxOxygen;
    total.damage += e.damage;
    total.meleeDamage += e.meleeDamage;
    total.rangedDamage += e.rangedDamage;
    total.armor += e.armor;
    total.acidResist += e.acidResist;
    total.fov += e.fov;
    total.sonarRadius += e.sonarRadius;
    total.harpoonRange += e.harpoonRange;
    total.sonarCostDelta += e.sonarCostDelta;
    total.sonarCooldownDelta += e.sonarCooldownDelta;
    total.shockDamage += e.shockDamage;
    total.shockCooldownDelta += e.shockCooldownDelta;
    total.abilityPower += e.abilityPower;
    total.abilityCostDelta += e.abilityCostDelta;
    total.abilityCooldownDelta += e.abilityCooldownDelta;
    total.ultimatePower += e.ultimatePower;
    total.ultimateRadius += e.ultimateRadius;
    total.ultimateCostDelta += e.ultimateCostDelta;
    total.ultChargePerTurn += e.ultChargePerTurn;
    total.ultChargeOnKill += e.ultChargeOnKill;
    total.ultChargeStart += e.ultChargeStart;
    total.startShield += e.startShield;
    total.startShieldTurns = std::max(total.startShieldTurns, e.startShieldTurns);
    total.regenEvery += e.regenEvery;
    total.stealthBonus += e.stealthBonus;
    total.shieldPower += e.shieldPower;
    total.oxygenRefillBonus += e.oxygenRefillBonus;
    total.critChance += e.critChance;
    total.itemDropChance += e.itemDropChance;
    total.tritiumGainPct += e.tritiumGainPct;
}

std::vector<ArtifactDef> makeBaseDefs() {
    std::vector<ArtifactDef> v = {
        {"Сердце И'Тарра", "Древняя живая ткань. Максимальная прочность корпуса +30.", {}, pal::Red},
        {"Лёгкие бездны", "Симбиотические жабры. Запас кислорода +30.", {}, pal::Cyan},
        {"Реакторный осколок", "Кристалл-накопитель. Максимум энергии +3.", {}, pal::Amber},
        {"Зуб титана", "Обломок клыка левиафана. Урон +2.", {}, pal::Text},
        {"Панцирь левиафана", "Броневые пластины. Входящий урон −2.", {}, pal::Green},
        {"Глаз бездны", "Око, видящее сквозь тьму. Обзор +1.", {}, pal::Violet},
        {"Эхолот предтеч", "Резонатор сонара. Радиус сонара +3.", {}, pal::Cyan},
        {"Резонатор эха", "Сонар стоит на 1 энергию меньше.", {}, pal::Cyan},
        {"Пульс глубин", "Перезарядка сонара −1 ход.", {}, pal::Cyan},
        {"Громовержец", "Электрический конденсатор. Урон разряда +4.", {}, pal::Violet},
        {"Клетка Фарадея", "Перезарядка разряда −1 ход.", {}, pal::Violet},
        {"Источник искр", "Микрогенератор. Заряд ультимативного умения +2 за ход.", {}, pal::Amber},
        {"Жатва эха", "Заряд ультимативного умения +4 за убийство.", {}, pal::Violet},
        {"Тлеющее сердце", "При погружении даёт щит 20 на 6 ходов.", {}, pal::Red},
        {"Кристалл регенерации", "Корпус восстанавливает 1 прочность каждые 5 ходов.", {}, pal::Green},
        {"Фантомный контур", "Теневой покров Наутилуса длится +2 хода.", {}, pal::Violet},
        {"Титановый контур", "Щит Батискафа прочнее на 5.", {}, pal::Text},
        {"Симбиотический узел", "Сила умений +4: щит, лечение и урон.", {}, pal::Green},
        {"Венец шторма", "Ультимативные умения мощнее на 6.", {}, pal::Amber},
        {"Звук бездны", "Радиус ультимативных умений +1.", {}, pal::Violet},
        {"Энергоёмкий контур", "Стоимость ультимативного умения −3 энергии.", {}, pal::Amber},
        {"Карбюратор", "Стоимость умения −1 энергии.", {}, pal::Amber},
        {"Ускоритель цикла", "Перезарядка умения −1 ход.", {}, pal::Amber},
        {"Алчный глаз", "Добыча трития +15%.", {}, pal::Yellow},
        {"Кровавый осколок", "Шанс критического удара +10%.", {}, pal::Red},
        {"Дар глубин", "Шанс редкой добычи с врагов +15%.", {}, pal::Green},
        {"Кислотостойкая мембрана", "Сопротивление кислоте +2.", {}, pal::Green},
        {"Барометр глубин", "Баллоны и воздушные карманы дают +10 кислорода.", {}, pal::Cyan},
        {"Дальний гарпун", "Дальность гарпуна +2.", {}, pal::Text},
        {"Клинок глубин", "Урон ближнего боя +2.", {}, pal::Red},
        {"Острие во тьме", "Урон гарпуна +2.", {}, pal::Cyan},
        {"Искра творения", "Погружение начинается с зарядом ультимативного умения +30%.", {}, pal::Yellow},
    };
    v[0].effect.maxHp = 30;
    v[1].effect.maxOxygen = 30;
    v[2].effect.maxEnergy = 3;
    v[3].effect.damage = 2;
    v[4].effect.armor = 2;
    v[5].effect.fov = 1;
    v[6].effect.sonarRadius = 3;
    v[7].effect.sonarCostDelta = -1;
    v[8].effect.sonarCooldownDelta = -1;
    v[9].effect.shockDamage = 4;
    v[10].effect.shockCooldownDelta = -1;
    v[11].effect.ultChargePerTurn = 2;
    v[12].effect.ultChargeOnKill = 4;
    v[13].effect.startShield = 20;
    v[13].effect.startShieldTurns = 6;
    v[14].effect.regenEvery = 5;
    v[15].effect.stealthBonus = 2;
    v[16].effect.shieldPower = 5;
    v[17].effect.abilityPower = 4;
    v[18].effect.ultimatePower = 6;
    v[19].effect.ultimateRadius = 1;
    v[20].effect.ultimateCostDelta = -3;
    v[21].effect.abilityCostDelta = -1;
    v[22].effect.abilityCooldownDelta = -1;
    v[23].effect.tritiumGainPct = 0.15f;
    v[24].effect.critChance = 0.10f;
    v[25].effect.itemDropChance = 0.15f;
    v[26].effect.acidResist = 2;
    v[27].effect.oxygenRefillBonus = 10;
    v[28].effect.harpoonRange = 2;
    v[29].effect.meleeDamage = 2;
    v[30].effect.rangedDamage = 2;
    v[31].effect.ultChargeStart = 30;
    return v;
}

}  // namespace

const std::vector<ArtifactDef>& artifactDefs() {
    static const std::vector<ArtifactDef> base = makeBaseDefs();
    static std::vector<ArtifactDef> cache;
    static unsigned cacheRevision = 0;
    if (cacheRevision != i18nRevision() || cache.size() != base.size()) {
        cache = base;
        for (ArtifactDef& def : cache) {
            def.name = tr(def.name);
            def.desc = tr(def.desc);
        }
        cacheRevision = i18nRevision();
    }
    return cache;
}

int artifactLevel(const Profile& profile, int id) {
    if (id < 0 || id >= ARTIFACT_COUNT) return 0;
    if (!profile.artifacts[static_cast<size_t>(id)]) return 0;
    return clampInt(profile.artifactLevels[static_cast<size_t>(id)], 1, ARTIFACT_MAX_LEVEL);
}

ArtifactEffect scaleArtifactEffect(const ArtifactEffect& base, int level) {
    const int k = clampInt(level, 1, ARTIFACT_MAX_LEVEL);
    ArtifactEffect e;
    e.maxHp = base.maxHp * k;
    e.maxEnergy = base.maxEnergy * k;
    e.maxOxygen = base.maxOxygen * k;
    e.damage = base.damage * k;
    e.meleeDamage = base.meleeDamage * k;
    e.rangedDamage = base.rangedDamage * k;
    e.armor = base.armor * k;
    e.acidResist = base.acidResist * k;
    e.fov = base.fov * k;
    e.sonarRadius = base.sonarRadius * k;
    e.harpoonRange = base.harpoonRange * k;
    e.sonarCostDelta = base.sonarCostDelta * k;
    e.sonarCooldownDelta = base.sonarCooldownDelta * k;
    e.shockDamage = base.shockDamage * k;
    e.shockCooldownDelta = base.shockCooldownDelta * k;
    e.abilityPower = base.abilityPower * k;
    e.abilityCostDelta = base.abilityCostDelta * k;
    e.abilityCooldownDelta = base.abilityCooldownDelta * k;
    e.ultimatePower = base.ultimatePower * k;
    e.ultimateRadius = base.ultimateRadius * k;
    e.ultimateCostDelta = base.ultimateCostDelta * k;
    e.ultChargePerTurn = base.ultChargePerTurn * k;
    e.ultChargeOnKill = base.ultChargeOnKill * k;
    e.ultChargeStart = base.ultChargeStart * k;
    e.startShield = base.startShield * k;
    // Only shield artifacts scale the duration; every other artifact keeps the
    // struct's zero-shield default so it cannot stretch somebody else's shield.
    e.startShieldTurns = base.startShield > 0 ? base.startShieldTurns * k : base.startShieldTurns;
    // «Every N» perks get more frequent instead of slower with the level.
    e.regenEvery = base.regenEvery > 0 ? std::max(1, (base.regenEvery + k / 2) / k) : 0;
    e.stealthBonus = base.stealthBonus * k;
    e.shieldPower = base.shieldPower * k;
    e.oxygenRefillBonus = base.oxygenRefillBonus * k;
    e.critChance = base.critChance * static_cast<float>(k);
    e.itemDropChance = base.itemDropChance * static_cast<float>(k);
    e.tritiumGainPct = base.tritiumGainPct * static_cast<float>(k);
    return e;
}

void sanitizeArtifactLevels(Profile& profile) {
    for (int i = 0; i < ARTIFACT_COUNT; ++i) {
        const size_t id = static_cast<size_t>(i);
        if (!profile.artifacts[id]) {
            profile.artifactLevels[id] = 0;
        } else {
            profile.artifactLevels[id] = clampInt(profile.artifactLevels[id], 1, ARTIFACT_MAX_LEVEL);
        }
    }
}

ArtifactEffect collectArtifactEffects(const Profile& profile, int shuttleIdx) {
    ArtifactEffect total;
    if (shuttleIdx < 0 || shuttleIdx >= SHUTTLE_COUNT) return total;
    const auto& defs = artifactDefs();
    for (int slot = 0; slot < ARTIFACT_SLOTS; ++slot) {
        const int stored = profile.artifactSlots[static_cast<size_t>(shuttleIdx)][static_cast<size_t>(slot)];
        if (stored <= 0) continue;
        const int id = stored - 1;
        if (id < 0 || id >= static_cast<int>(defs.size())) continue;
        const int level = artifactLevel(profile, id);
        if (level <= 0) continue;
        addEffect(total, scaleArtifactEffect(defs[static_cast<size_t>(id)].effect, level));
    }
    return total;
}

void sanitizeArtifactLoadout(Profile& profile) {
    for (int sh = 0; sh < SHUTTLE_COUNT; ++sh) {
        bool used[ARTIFACT_COUNT] = {};
        for (int slot = 0; slot < ARTIFACT_SLOTS; ++slot) {
            int& stored = profile.artifactSlots[static_cast<size_t>(sh)][static_cast<size_t>(slot)];
            if (stored <= 0) {
                stored = 0;
                continue;
            }
            const int id = stored - 1;
            if (id < 0 || id >= ARTIFACT_COUNT || !profile.artifacts[static_cast<size_t>(id)] ||
                used[static_cast<size_t>(id)]) {
                stored = 0;
                continue;
            }
            used[static_cast<size_t>(id)] = true;
        }
    }
}

int lowestArtifactLevel(const Profile& profile) {
    int lowest = 0;
    for (int i = 0; i < ARTIFACT_COUNT; ++i) {
        const int level = artifactLevel(profile, i);
        if (level <= 0) continue;
        if (lowest == 0 || level < lowest) lowest = level;
    }
    return lowest;
}

int lowestArtifactLevelCount(const Profile& profile) {
    const int lowest = lowestArtifactLevel(profile);
    if (lowest <= 0) return 0;
    int count = 0;
    for (int i = 0; i < ARTIFACT_COUNT; ++i)
        if (artifactLevel(profile, i) == lowest) ++count;
    return count;
}

bool canFuseArtifacts(const Profile& profile) {
    if (countOwnedArtifacts(profile) != ARTIFACT_COUNT) return false;
    const int lowest = lowestArtifactLevel(profile);
    return lowest > 0 && lowest < ARTIFACT_MAX_LEVEL;
}

ArtifactFusionResult fuseArtifacts(Profile& profile, RNG& rng) {
    ArtifactFusionResult result;
    if (!canFuseArtifacts(profile)) return result;
    const int lowest = lowestArtifactLevel(profile);
    std::vector<int> candidates;
    for (int i = 0; i < ARTIFACT_COUNT; ++i)
        if (artifactLevel(profile, i) == lowest) candidates.push_back(i);
    if (candidates.empty()) return result;

    const int pick = candidates[static_cast<size_t>(rng.range(0, static_cast<int>(candidates.size()) - 1))];
    for (int i = 0; i < ARTIFACT_COUNT; ++i) {
        const int level = artifactLevel(profile, i);
        if (level <= 0) {
            profile.artifacts[static_cast<size_t>(i)] = false;
            profile.artifactLevels[static_cast<size_t>(i)] = 0;
            continue;
        }
        if (level == lowest && i != pick) {
            // Every fused artifact of the lowest tier is destroyed.
            profile.artifacts[static_cast<size_t>(i)] = false;
            profile.artifactLevels[static_cast<size_t>(i)] = 0;
            ++result.destroyed;
        } else if (i == pick) {
            // The random winner is «another» artifact one level up; artifacts
            // that already sit on higher levels are never overwritten.
            profile.artifactLevels[static_cast<size_t>(i)] = lowest + 1;
        } else {
            if (level > lowest) ++result.preserved;
            profile.artifactLevels[static_cast<size_t>(i)] = level;
        }
    }
    profile.artifacts[static_cast<size_t>(pick)] = true;
    profile.artifactLevels[static_cast<size_t>(pick)] = lowest + 1;
    sanitizeArtifactLoadout(profile);
    sanitizeArtifactLevels(profile);

    result.ok = true;
    result.artifactId = pick;
    result.fromLevel = lowest;
    result.level = lowest + 1;
    return result;
}

ArtifactDrop rollArtifactDrop(const Profile& profile, RNG& rng) {
    const std::array<bool, ARTIFACT_COUNT> none{};
    return rollArtifactDrop(profile, none, rng);
}

ArtifactDrop rollArtifactDrop(const Profile& profile, const std::array<bool, ARTIFACT_COUNT>& pending, RNG& rng) {
    ArtifactDrop drop;
    drop.artifactId = rng.range(0, ARTIFACT_COUNT - 1);
    const size_t id = static_cast<size_t>(drop.artifactId);
    drop.granted = !profile.artifacts[id] && !pending[id];
    return drop;
}

bool artifactCollectionFull(const Profile& profile, const std::array<bool, ARTIFACT_COUNT>& pending) {
    for (int i = 0; i < ARTIFACT_COUNT; ++i) {
        const size_t id = static_cast<size_t>(i);
        if (!profile.artifacts[id] && !pending[id]) return false;
    }
    return true;
}

void commitPendingArtifacts(Profile& profile, const std::array<bool, ARTIFACT_COUNT>& pending) {
    for (int i = 0; i < ARTIFACT_COUNT; ++i) {
        if (!pending[static_cast<size_t>(i)]) continue;
        profile.artifacts[static_cast<size_t>(i)] = true;
        if (profile.artifactLevels[static_cast<size_t>(i)] < 1)
            profile.artifactLevels[static_cast<size_t>(i)] = 1;
    }
    sanitizeArtifactLevels(profile);
}

int countOwnedArtifacts(const Profile& profile) {
    int n = 0;
    for (bool owned : profile.artifacts) n += owned ? 1 : 0;
    return n;
}

}  // namespace triton
