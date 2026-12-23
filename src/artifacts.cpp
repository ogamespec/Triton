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

ArtifactEffect collectArtifactEffects(const Profile& profile, int shuttleIdx) {
    ArtifactEffect total;
    if (shuttleIdx < 0 || shuttleIdx >= SHUTTLE_COUNT) return total;
    const auto& defs = artifactDefs();
    for (int slot = 0; slot < ARTIFACT_SLOTS; ++slot) {
        const int stored = profile.artifactSlots[static_cast<size_t>(shuttleIdx)][static_cast<size_t>(slot)];
        if (stored <= 0) continue;
        const int id = stored - 1;
        if (id < 0 || id >= static_cast<int>(defs.size())) continue;
        if (!profile.artifacts[static_cast<size_t>(id)]) continue;
        addEffect(total, defs[static_cast<size_t>(id)].effect);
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

int grantRandomUnownedArtifact(Profile& profile, RNG& rng) {
    std::vector<int> pool;
    for (int i = 0; i < ARTIFACT_COUNT; ++i)
        if (!profile.artifacts[static_cast<size_t>(i)]) pool.push_back(i);
    if (pool.empty()) return -1;
    const int pick = pool[static_cast<size_t>(rng.range(0, static_cast<int>(pool.size()) - 1))];
    profile.artifacts[static_cast<size_t>(pick)] = true;
    return pick;
}

int grantRandomUnownedArtifact(Profile& profile, std::array<bool, ARTIFACT_COUNT>& pending, RNG& rng) {
    std::vector<int> pool;
    for (int i = 0; i < ARTIFACT_COUNT; ++i) {
        const size_t slot = static_cast<size_t>(i);
        if (!profile.artifacts[slot] && !pending[slot]) pool.push_back(i);
    }
    if (pool.empty()) return -1;
    const int pick = pool[static_cast<size_t>(rng.range(0, static_cast<int>(pool.size()) - 1))];
    pending[static_cast<size_t>(pick)] = true;
    return pick;
}

void commitPendingArtifacts(Profile& profile, const std::array<bool, ARTIFACT_COUNT>& pending) {
    for (int i = 0; i < ARTIFACT_COUNT; ++i)
        if (pending[static_cast<size_t>(i)]) profile.artifacts[static_cast<size_t>(i)] = true;
}

int countOwnedArtifacts(const Profile& profile) {
    int n = 0;
    for (bool owned : profile.artifacts) n += owned ? 1 : 0;
    return n;
}

}  // namespace triton
