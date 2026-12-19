#include "data.h"

#include "sprites.h"

#include <ctime>

namespace triton {

namespace {
constexpr Color H(uint32_t v) {
    return rgba((v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff, 255);
}

// Every definition table is authored once in Russian and mirrored into the
// active language. The cache is rebuilt whenever the language changes.
template <typename Container, typename Localizer>
const Container& localized(const Container& base, Container& cache, unsigned& cacheRevision, Localizer localize) {
    const unsigned revision = i18nRevision();
    if (cacheRevision != revision) {
        cache = base;
        for (auto& entry : cache) localize(entry);
        cacheRevision = revision;
    }
    return cache;
}
}  // namespace

const std::vector<EnemyDef>& enemyDefs() {
    static const std::vector<EnemyDef> base = {
        EnemyDef{.id = "medusa",
                 .name = "Тритиевая медуза",
                 .desc = "Биолюминесцентная форма жизни, первый контакт в зоне крушения. Пассивно дрейфует и "
                         "накапливает тритий в пульсирующем куполе.",
                 .role = "Источник трития",
                 .habitat = "Зона крушения, мелководье",
                 .behavior = "Пассивный дрейф",
                 .ai = AI::Passive,
                 .special = Special::None,
                 .hp = 8,
                 .dmg = 0,
                 .armor = 0,
                 .range = 0,
                 .aggro = 0,
                 .tritium = 3,
                 .sprite = SpriteId::Jelly,
                 .glow = rgba(89, 240, 240)},
        EnemyDef{.id = "crab",
                 .name = "Стеклянный краб",
                 .desc = "Прозрачный панцирь скрывает органику. При опасности замирает или удирает, а в углу "
                         "больно щиплет.",
                 .role = "Ресурс: чистый хитин",
                 .habitat = "Донные расщелины",
                 .behavior = "Прячется и убегает",
                 .ai = AI::Skittish,
                 .special = Special::None,
                 .hp = 11,
                 .dmg = 3,
                 .armor = 1,
                 .range = 0,
                 .aggro = 5,
                 .tritium = 2,
                 .sprite = SpriteId::Crab,
                 .glow = rgba(90, 220, 200)},
        EnemyDef{.id = "minnow",
                 .name = "Триевая зубатка",
                 .desc = "Крошечная рыба с кристаллизованными зубами. Поодиночке безвредна, стаей опасна.",
                 .role = "Стайный хищник",
                 .habitat = "Биолюминесцентные поля",
                 .behavior = "Атакует стаей",
                 .ai = AI::Chaser,
                 .special = Special::None,
                 .hp = 6,
                 .dmg = 2,
                 .armor = 0,
                 .range = 0,
                 .aggro = 6,
                 .tritium = 1,
                 .sprite = SpriteId::Minnow,
                 .glow = rgba(120, 240, 190),
                 .canSwarm = true},
        EnemyDef{.id = "lurkfin",
                 .name = "Глубинный щупальцезуб",
                 .desc = "Засадный хищник, маскирующийся под водоросли. Выстреливает зубчатым щупальцем, когда "
                         "добыча подплывает близко.",
                 .role = "Засадник",
                 .habitat = "Камни и водоросли",
                 .behavior = "Скрытая атака",
                 .ai = AI::Ambusher,
                 .special = Special::None,
                 .hp = 20,
                 .dmg = 5,
                 .armor = 1,
                 .range = 0,
                 .aggro = 7,
                 .tritium = 3,
                 .sprite = SpriteId::Lurkfin,
                 .glow = rgba(74, 200, 160)},
        EnemyDef{.id = "prowler",
                 .name = "Эхолокатор",
                 .desc = "Слепой охотник, читающий мир звуковыми импульсами. Его крик дезориентирует и высасывает "
                         "энергию.",
                 .role = "Дальний охотник",
                 .habitat = "Пещеры и руины",
                 .behavior = "Эхолокация",
                 .ai = AI::Ranged,
                 .special = Special::EnergyDrain,
                 .hp = 18,
                 .dmg = 4,
                 .armor = 0,
                 .range = 4,
                 .aggro = 7,
                 .tritium = 3,
                 .sprite = SpriteId::Prowler,
                 .glow = rgba(89, 240, 240)},
        EnemyDef{.id = "ray",
                 .name = "Электроскат",
                 .desc = "Плоский скат с рисунком электрической схемы на спине. Разряд бьёт по корпусу и "
                         "оборудованию.",
                 .role = "Электрический хищник",
                 .habitat = "Вулканические оазисы",
                 .behavior = "Разряд на дистанции",
                 .ai = AI::Ranged,
                 .special = Special::EnergyDrain,
                 .hp = 16,
                 .dmg = 4,
                 .armor = 0,
                 .range = 4,
                 .aggro = 6,
                 .tritium = 3,
                 .sprite = SpriteId::Ray,
                 .glow = rgba(255, 224, 130)},
        EnemyDef{.id = "borer",
                 .name = "Бронерыл",
                 .desc = "Твёрдое вращающееся рыло пробивает скалы. Оставляет за собой новые проходы и облака "
                         "пыли.",
                 .role = "Разрушитель стен",
                 .habitat = "Туннели и вулканические породы",
                 .behavior = "Таран и бурение",
                 .ai = AI::Chaser,
                 .special = Special::WallBreaker,
                 .hp = 28,
                 .dmg = 6,
                 .armor = 2,
                 .range = 0,
                 .aggro = 7,
                 .tritium = 4,
                 .sprite = SpriteId::Borer,
                 .glow = rgba(240, 138, 70)},
        EnemyDef{.id = "cteno",
                 .name = "Гребневик-бритва",
                 .desc = "Тело обрамлено рядами режущих пластин. Опасен вблизи, но уязвим для стрельбы.",
                 .role = "Ближний хищник",
                 .habitat = "Рифы и пещеры",
                 .behavior = "Режущая аура",
                 .ai = AI::Chaser,
                 .special = Special::Thorns,
                 .hp = 14,
                 .dmg = 4,
                 .armor = 0,
                 .range = 0,
                 .aggro = 7,
                 .tritium = 3,
                 .sprite = SpriteId::Cteno,
                 .glow = rgba(224, 102, 255)},
        EnemyDef{.id = "shade",
                 .name = "Тенеплавник",
                 .desc = "Огромные плавники накрывают жертву, как сетью, погружая её в темноту и панику.",
                 .role = "Ослепляющий хищник",
                 .habitat = "Глубинные разломы",
                 .behavior = "Гасит свет",
                 .ai = AI::Chaser,
                 .special = Special::Blind,
                 .hp = 24,
                 .dmg = 5,
                 .armor = 1,
                 .range = 0,
                 .aggro = 7,
                 .tritium = 4,
                 .sprite = SpriteId::Shade,
                 .glow = rgba(157, 120, 255)},
        EnemyDef{.id = "scorpion",
                 .name = "Шепчущая скорпена",
                 .desc = "Мастер маскировки. Психический шёпот путает мысли, гасит энергию и вселяет страх.",
                 .role = "МИНИ-БОСС · Шепчущая скорпена",
                 .habitat = "Искажённые воды",
                 .behavior = "Шёпот и голограммы",
                 .ai = AI::Ranged,
                 .special = Special::Whisper,
                 .hp = 46,
                 .dmg = 6,
                 .armor = 1,
                 .range = 4,
                 .aggro = 9,
                 .tritium = 8,
                 .sprite = SpriteId::Scorpion,
                 .glow = rgba(224, 102, 255),
                 .elite = true},
        EnemyDef{.id = "nautiloid",
                 .name = "Спиральный моллюск-убийца",
                 .desc = "Живёт в испещрённой рунами раковине. Стреляет кальцинированными шипами и бьёт ударной "
                         "волной.",
                 .role = "Крупный хищник",
                 .habitat = "Коралловые города",
                 .behavior = "Шипы и волны",
                 .ai = AI::Ranged,
                 .special = Special::None,
                 .hp = 34,
                 .dmg = 7,
                 .armor = 2,
                 .range = 5,
                 .aggro = 8,
                 .tritium = 7,
                 .sprite = SpriteId::Nautiloid,
                 .glow = rgba(255, 150, 180)},
        EnemyDef{.id = "keeper",
                 .name = "Страж руин",
                 .desc = "Роботизированная конструкция у руин Древних. Лазерный луч и призыв дронов охраняют "
                         "наследие И'Тарров.",
                 .role = "БОСС · Страж руин",
                 .habitat = "Ковчег-Семя",
                 .behavior = "Луч и призыв дронов",
                 .ai = AI::Ranged,
                 .special = Special::Summon,
                 .hp = 64,
                 .dmg = 8,
                 .armor = 2,
                 .range = 5,
                 .aggro = 10,
                 .tritium = 12,
                 .sprite = SpriteId::Keeper,
                 .glow = rgba(255, 190, 92),
                 .boss = true,
                 .mechanical = true},
        EnemyDef{.id = "crypto",
                 .name = "Криптохранитель",
                 .desc = "Биомеханический гибрид в коконе. Психические атаки и энергетические всплески защищают "
                         "данные.",
                 .role = "БОСС · Криптохранитель",
                 .habitat = "Глубоководный ядрёный",
                 .behavior = "Пси-шёпот и барьер",
                 .ai = AI::Ranged,
                 .special = Special::Whisper,
                 .hp = 76,
                 .dmg = 8,
                 .armor = 2,
                 .range = 5,
                 .aggro = 10,
                 .tritium = 14,
                 .sprite = SpriteId::Crypto,
                 .glow = rgba(157, 120, 255),
                 .boss = true,
                 .mechanical = true},
        EnemyDef{.id = "mimic",
                 .name = "Химера-мимик",
                 .desc = "Притворяется скоплением трития. Атакует в упор, когда добыча теряет бдительность.",
                 .role = "Мимик",
                 .habitat = "Искажения, руины",
                 .behavior = "Маскировка под ресурс",
                 .ai = AI::Chaser,
                 .special = Special::Disguise,
                 .hp = 22,
                 .dmg = 6,
                 .armor = 1,
                 .range = 0,
                 .aggro = 2,
                 .tritium = 5,
                 .sprite = SpriteId::Mimic,
                 .glow = rgba(255, 92, 170)},
        EnemyDef{.id = "weaver",
                 .name = "Ткач Реальности",
                 .desc = "Искажает пространство вокруг себя: мерцает, исчезает и возникает в другом месте.",
                 .role = "ЭЛИТА · Ткач Реальности",
                 .habitat = "Искажения",
                 .behavior = "Телепортация",
                 .ai = AI::Ranged,
                 .special = Special::Blink,
                 .hp = 42,
                 .dmg = 6,
                 .armor = 1,
                 .range = 4,
                 .aggro = 9,
                 .tritium = 8,
                 .sprite = SpriteId::Weaver,
                 .glow = rgba(224, 102, 255),
                 .elite = true},
        EnemyDef{.id = "maw",
                 .name = "Пожиратель Глубин",
                 .desc = "Гигантский слепой червь, чувствующий вибрации и тепло. Его цель — проглотить батискаф "
                         "целиком.",
                 .role = "БОСС · Пожиратель Глубин",
                 .habitat = "Тихий конец",
                 .behavior = "Ударная волна и бросок",
                 .ai = AI::Ranged,
                 .special = Special::Shockwave,
                 .hp = 120,
                 .dmg = 10,
                 .armor = 2,
                 .range = 4,
                 .aggro = 12,
                 .tritium = 20,
                 .sprite = SpriteId::Maw,
                 .glow = rgba(255, 92, 110),
                 .boss = true},
        EnemyDef{.id = "drone",
                 .name = "Дрон-охранник",
                 .desc = "Автономный дрон-помощник Стража. Слаб поодиночке, опасен в стае.",
                 .role = "Призванный помощник",
                 .habitat = "Руины",
                 .behavior = "Преследование",
                 .ai = AI::Chaser,
                 .special = Special::None,
                 .hp = 12,
                 .dmg = 3,
                 .armor = 1,
                 .range = 0,
                 .aggro = 8,
                 .tritium = 1,
                 .sprite = SpriteId::Drone,
                 .glow = rgba(255, 190, 92),
                 .mechanical = true},
    };
    static std::vector<EnemyDef> cache;
    static unsigned cacheRevision = 0;
    return localized(base, cache, cacheRevision, [](EnemyDef& d) {
        d.name = tr(d.name);
        d.desc = tr(d.desc);
        d.role = tr(d.role);
        d.habitat = tr(d.habitat);
        d.behavior = tr(d.behavior);
    });
}

const EnemyDef& enemyDef(int id) {
    const auto& all = enemyDefs();
    if (id < 0 || id >= static_cast<int>(all.size())) return all[E_DRONE];
    return all[id];
}

const std::vector<BiomeDef>& biomeDefs() {
    static const std::vector<BiomeDef> base = {
        BiomeDef{
            .sectorLine = "СЕКТОР 01 // БИОСФЕРА",
            .chapter = "БИОЛЮМИНЕСЦЕНТНАЯ ТЬМА",
            .tagline = "Первое погружение. Свет здесь — приманка.",
            .depthLabel = "ГЛУБИНА 1 200 М",
            .primaryLayout = LayoutKind::Caves,
            .altLayout = LayoutKind::Tunnels,
            .altChance = 0.25f,
            .wallStyle = WallStyle::Rock,
            .palette = Palette{H(0x0d2e3a), H(0x123a48), H(0x1f5662), H(0x06131c), H(0x0b2330),
                               H(0x1f525f), H(0x082333), H(0x11465c), H(0x18402a), H(0x35804f),
                               H(0x02070d), H(0x041019), H(0x59f0f0), H(0x4dd692)},
            .nameAdj = {"Мерцающие", "Стеклянные", "Тихие", "Лучевые", "Затонувшие"},
            .nameNoun = {"сады", "поляны", "гроты", "рифели", "ниши"},
            .enemyPool = {E_MEDUSA, E_MEDUSA, E_CRAB, E_CRAB, E_MINNOW, E_MINNOW, E_LURKFIN, E_CTENO},
            .bossId = -1,
            .eliteId = -1,
            .enemyBase = 8,
            .tritiumNodes = 11,
            .tritiumYield = 1.0f,
            .waterBlobs = 2,
            .acidBlobs = 1,
            .ventSpots = 1,
            .extraTerminals = 0,
            .finalSector = false,
            .enterLog = "Глубина дышит светом. Впереди — мерцающие поля и первые обитатели Тритона."},
        BiomeDef{
            .sectorLine = "СЕКТОР 02 // ГЕОТЕРМАЛЬНАЯ ЗОНА",
            .chapter = "ВУЛКАНИЧЕСКИЕ ОАЗИСЫ",
            .tagline = "Тепло и жизнь среди абиссальной пустоты.",
            .depthLabel = "ГЛУБИНА 2 900 М",
            .primaryLayout = LayoutKind::Tunnels,
            .altLayout = LayoutKind::Caves,
            .altChance = 0.25f,
            .wallStyle = WallStyle::Volcanic,
            .palette = Palette{H(0x352327), H(0x422b2c), H(0x6a4238), H(0x190f13), H(0x2d1b1e),
                               H(0x613a34), H(0x15242c), H(0x203b45), H(0x3d3a1f), H(0x86893f),
                               H(0x090508), H(0x160c0e), H(0xff9a4a), H(0xffd166)},
            .nameAdj = {"Раскалённые", "Кузнечные", "Багровые", "Гейзерные", "Трещинные"},
            .nameNoun = {"оазисы", "жерла", "кузницы", "гряды", "котлы"},
            .enemyPool = {E_CRAB, E_LURKFIN, E_RAY, E_BORER, E_CTENO, E_MINNOW, E_MINNOW, E_PROWLER},
            .bossId = -1,
            .eliteId = -1,
            .enemyBase = 9,
            .tritiumNodes = 12,
            .tritiumYield = 1.05f,
            .waterBlobs = 1,
            .acidBlobs = 2,
            .ventSpots = 5,
            .extraTerminals = 0,
            .finalSector = false,
            .enterLog = "Тёплые течения выносят вас к вулканическим оазисам. Здесь жизнь кипит — в прямом смысле."},
        BiomeDef{
            .sectorLine = "СЕКТОР 03 // РУИНЫ ДЕРЕЛИКТОВ",
            .chapter = "КОВЧЕГ-СЕМЯ",
            .tagline = "Внутри руин Древних. Стены помнят чужие голоса.",
            .depthLabel = "ГЛУБИНА 4 600 М",
            .primaryLayout = LayoutKind::Rooms,
            .altLayout = LayoutKind::Tunnels,
            .altChance = 0.25f,
            .wallStyle = WallStyle::Ruins,
            .palette = Palette{H(0x1a3042), H(0x203c50), H(0x365f78), H(0x0c1b29), H(0x193244),
                               H(0x3f627a), H(0x0c2130), H(0x183c50), H(0x223e31), H(0x4b8760),
                               H(0x040b12), H(0x08121b), H(0x5be8dc), H(0xb1e8e2)},
            .nameAdj = {"Утопленные", "Рунные", "Забытые", "Гулкие", "Хрустальные"},
            .nameNoun = {"галереи", "ярусы", "залы", "переходы", "своды"},
            .enemyPool = {E_PROWLER, E_PROWLER, E_DRONE, E_DRONE, E_LURKFIN, E_BORER, E_RAY, E_CRAB},
            .bossId = E_KEEPER,
            .eliteId = -1,
            .enemyBase = 8,
            .tritiumNodes = 12,
            .tritiumYield = 1.05f,
            .waterBlobs = 1,
            .acidBlobs = 2,
            .ventSpots = 2,
            .extraTerminals = 1,
            .finalSector = false,
            .enterLog = "Ковчег-Семя нависает над вами. Где-то в глубине просыпается страж."},
        BiomeDef{
            .sectorLine = "СЕКТОР 04 // АНОМАЛЬНАЯ ЗОНА",
            .chapter = "ИСКАЖЕНИЯ",
            .tagline = "Пространство здесь гнётся под чужим взглядом.",
            .depthLabel = "ГЛУБИНА 6 100 М",
            .primaryLayout = LayoutKind::Caves,
            .altLayout = LayoutKind::Rooms,
            .altChance = 0.3f,
            .wallStyle = WallStyle::Crystal,
            .palette = Palette{H(0x2a1e47), H(0x33265a), H(0x513b80), H(0x140e27), H(0x251a44),
                               H(0x4e3883), H(0x131b36), H(0x232b5e), H(0x3a2549), H(0x8d5ca0),
                               H(0x05040c), H(0x0c0918), H(0xd980ff), H(0x6de5ff)},
            .nameAdj = {"Искажённые", "Зеркальные", "Мерцающие", "Ложные", "Сдвинутые"},
            .nameNoun = {"переходы", "комнаты", "коридоры", "отражения", "пределы"},
            .enemyPool = {E_SHADE, E_SHADE, E_CTENO, E_PROWLER, E_MINNOW, E_MINNOW, E_WEAVER},
            .bossId = E_SCORPION,
            .eliteId = -1,
            .enemyBase = 8,
            .tritiumNodes = 12,
            .tritiumYield = 1.1f,
            .waterBlobs = 2,
            .acidBlobs = 1,
            .ventSpots = 2,
            .extraTerminals = 0,
            .finalSector = false,
            .enterLog = "Реальность дрожит на краях зрения. Шёпот скорпены уже здесь."},
        BiomeDef{
            .sectorLine = "СЕКТОР 05 // ПРИЛИВНЫЙ ПОЯС",
            .chapter = "ВЕЛИКИЙ ОТЛИВ",
            .tagline = "Прилив обнажает то, что должно было остаться скрытым.",
            .depthLabel = "ГЛУБИНА 7 800 М",
            .primaryLayout = LayoutKind::Tunnels,
            .altLayout = LayoutKind::Caves,
            .altChance = 0.3f,
            .wallStyle = WallStyle::Rock,
            .palette = Palette{H(0x153b3d), H(0x1b4748), H(0x2f6b68), H(0x091b20), H(0x123237),
                               H(0x2e6664), H(0x0a2838), H(0x164b66), H(0x29462f), H(0x638c52),
                               H(0x02090d), H(0x051217), H(0x6ff0cb), H(0x5ac8ff)},
            .nameAdj = {"Отливные", "Приливные", "Зелёные", "Солёные", "Обнажённые"},
            .nameNoun = {"каналы", "цистерны", "лагуны", "тоннели", "пороги"},
            .enemyPool = {E_MINNOW, E_MINNOW, E_CRAB, E_RAY, E_LURKFIN, E_SHADE, E_CTENO, E_BORER},
            .bossId = -1,
            .eliteId = E_NAUTILOID,
            .enemyBase = 9,
            .tritiumNodes = 13,
            .tritiumYield = 1.1f,
            .waterBlobs = 5,
            .acidBlobs = 2,
            .ventSpots = 2,
            .extraTerminals = 0,
            .finalSector = false,
            .enterLog = "Отлив обнажил древние тоннели. Вода возвращается — и она не одна."},
        BiomeDef{
            .sectorLine = "СЕКТОР 06 // БИОЛЮМИНЕСЦЕНТНЫЙ РИФ",
            .chapter = "КОРАЛЛОВЫЙ МЕГАПОЛИС",
            .tagline = "Дрейфующий риф — целый мир, полный жизни и трития.",
            .depthLabel = "ГЛУБИНА 9 000 М",
            .primaryLayout = LayoutKind::Caves,
            .altLayout = LayoutKind::Tunnels,
            .altChance = 0.25f,
            .wallStyle = WallStyle::Coral,
            .palette = Palette{H(0x382447), H(0x432c55), H(0x6f4a7d), H(0x1b1127), H(0x33213e),
                               H(0x75436c), H(0x14213e), H(0x243f68), H(0x482a50), H(0xa65a82),
                               H(0x07040e), H(0x100a19), H(0xff87b6), H(0x6aead4)},
            .nameAdj = {"Коралловые", "Поющие", "Пурпурные", "Дрейфующие", "Цветущие"},
            .nameNoun = {"террасы", "сады", "шпили", "мегаполисы", "купола"},
            .enemyPool = {E_MEDUSA, E_MEDUSA, E_CRAB, E_MINNOW, E_CTENO, E_SHADE, E_RAY, E_NAUTILOID},
            .bossId = -1,
            .eliteId = -1,
            .enemyBase = 9,
            .tritiumNodes = 17,
            .tritiumYield = 1.3f,
            .waterBlobs = 3,
            .acidBlobs = 1,
            .ventSpots = 1,
            .extraTerminals = 0,
            .finalSector = false,
            .enterLog = "Риф поёт на тысячу голосов. Здесь трития больше, чем где-либо ещё."},
        BiomeDef{
            .sectorLine = "СЕКТОР 07 // СЕРДЦЕ АНОМАЛИИ",
            .chapter = "ГЛУБОКОВОДНЫЙ ЯДРЁНЫЙ",
            .tagline = "Тритий здесь не ресурс. Здесь он — кровь планеты.",
            .depthLabel = "ГЛУБИНА 10 400 М",
            .primaryLayout = LayoutKind::Rooms,
            .altLayout = LayoutKind::Caves,
            .altChance = 0.3f,
            .wallStyle = WallStyle::Crystal,
            .palette = Palette{H(0x1a392e), H(0x204538), H(0x3a6f5a), H(0x0b1a15), H(0x173128),
                               H(0x407563), H(0x0d2531), H(0x1c4b60), H(0x353d25), H(0x8b9b48),
                               H(0x030a08), H(0x071410), H(0x82ffb8), H(0xffd67c)},
            .nameAdj = {"Пульсирующие", "Изумрудные", "Ядрёные", "Гудящие", "Золотые"},
            .nameNoun = {"камеры", "жилы", "своды", "колодцы", "контуры"},
            .enemyPool = {E_RAY, E_RAY, E_PROWLER, E_PROWLER, E_DRONE, E_DRONE, E_CTENO, E_SHADE, E_LURKFIN},
            .bossId = E_CRYPTO,
            .eliteId = -1,
            .enemyBase = 8,
            .tritiumNodes = 13,
            .tritiumYield = 1.25f,
            .waterBlobs = 2,
            .acidBlobs = 2,
            .ventSpots = 3,
            .extraTerminals = 0,
            .finalSector = false,
            .enterLog = "Давление растёт. В стенах пульсирует свет — ядро близко."},
        BiomeDef{
            .sectorLine = "СЕКТОР 08 // ПОСЛЕДНИЙ КОВЧЕГ",
            .chapter = "СПЯЩИЙ В БЕЗДНЕ",
            .tagline = "Здесь спит то, что видело гибель И'Тарров.",
            .depthLabel = "ГЛУБИНА 11 200 М",
            .primaryLayout = LayoutKind::Rooms,
            .altLayout = LayoutKind::Tunnels,
            .altChance = 0.35f,
            .wallStyle = WallStyle::Ship,
            .palette = Palette{H(0x1a2842), H(0x223452), H(0x3c567e), H(0x0b1220), H(0x1a2a45),
                               H(0x405b8c), H(0x0d1c2d), H(0x1c3c59), H(0x2b2c4a), H(0x696aa8),
                               H(0x03060c), H(0x060b14), H(0x98a8ff), H(0x7ae8ff)},
            .nameAdj = {"Спящие", "Мёртвые", "Тёмные", "Последние", "Молчащие"},
            .nameNoun = {"отсеки", "трюмы", "палубы", "лабиринты", "кельи"},
            .enemyPool = {E_SHADE, E_SHADE, E_NAUTILOID, E_BORER, E_WEAVER, E_PROWLER, E_LURKFIN, E_CTENO, E_DRONE},
            .bossId = -1,
            .eliteId = E_WEAVER,
            .enemyBase = 9,
            .tritiumNodes = 12,
            .tritiumYield = 1.25f,
            .waterBlobs = 1,
            .acidBlobs = 2,
            .ventSpots = 1,
            .extraTerminals = 1,
            .finalSector = false,
            .enterLog = "Ковчег мёртв, но его коридоры всё ещё дышат. Слушайте шёпот."},
        BiomeDef{
            .sectorLine = "СЕКТОР 09 // ЯДРО ТРИТОНА",
            .chapter = "ТИХИЙ КОНЕЦ",
            .tagline = "Сердце Тритона. Последний выбор — за вами.",
            .depthLabel = "ГЛУБИНА 12 000 М",
            .primaryLayout = LayoutKind::Rooms,
            .altLayout = LayoutKind::Rooms,
            .altChance = 0.0f,
            .wallStyle = WallStyle::Core,
            .palette = Palette{H(0x1a3340), H(0x213e4e), H(0x3e6579), H(0x0a1720), H(0x172b3a),
                               H(0x456d86), H(0x0c2234), H(0x1b4664), H(0x233e3d), H(0x5a9690),
                               H(0x03070c), H(0x07101a), H(0xa8efff), H(0xffffff)},
            .nameAdj = {"Последние", "Стеклянные", "Ледяные", "Тихоокеанские", "Нулевые"},
            .nameNoun = {"пределы", "чертоги", "своды", "алтари", "врата"},
            .enemyPool = {E_SHADE, E_RAY, E_BORER, E_CTENO, E_PROWLER, E_DRONE, E_NAUTILOID},
            .bossId = E_MAW,
            .eliteId = -1,
            .enemyBase = 8,
            .tritiumNodes = 8,
            .tritiumYield = 1.25f,
            .waterBlobs = 1,
            .acidBlobs = 1,
            .ventSpots = 1,
            .extraTerminals = 0,
            .finalSector = true,
            .enterLog = "Ядро. Здесь всё началось. Здесь всё может закончиться."},
    };
    static std::vector<BiomeDef> cache;
    static unsigned cacheRevision = 0;
    return localized(base, cache, cacheRevision, [](BiomeDef& d) {
        d.sectorLine = tr(d.sectorLine);
        d.chapter = tr(d.chapter);
        d.tagline = tr(d.tagline);
        d.depthLabel = tr(d.depthLabel);
        d.enterLog = tr(d.enterLog);
        for (auto& s : d.nameAdj) s = tr(s);
        for (auto& s : d.nameNoun) s = tr(s);
    });
}

const BiomeDef& biomeDef(int id) {
    const auto& all = biomeDefs();
    if (id < 0 || id >= static_cast<int>(all.size())) return all[0];
    return all[id];
}

const std::vector<LoreDef>& loreDefs() {
    static const std::vector<LoreDef> base = {
        {"Зарождение идеи", "Кристаллическое ядро, Сектор 0",
         "Законы энтропии неумолимы. Вселенная угаснет. Наше сознание, наша песня — исчезнет. Мы, И'Тарры, не "
         "можем принять эту участь. Мы должны найти способ сохранить Голос Жизни. Начать Великий Проект."},
        {"Технология сна", "Чертежи Ковчега-Семени, Сектор 1",
         "Квантовые нити реальности можно сплести в новую форму. Мы создадим носители — Ковчеги-Семена. Они "
         "будут записывать не данные, а саму суть разума: паттерны, эмоции, память. Саму песню вида."},
        {"Первый Хор", "Испытательный стенд, Сектор 2",
         "Первый Хор создан. Сознание И'Тарров синхронизировано. Мы слышим друг друга без слов. Это прекрасно и "
         "ужасающе. Мы — Единое. Это доказательство концепции. Проект «Вечный Хор» возможен."},
        {"Миссия Ковчегов", "Диспетчерская миссий, Сектор 3",
         "Ковчеги-Семена отправляются. Их цель — найти дикие хоры, зарождающиеся разумы. Наблюдать. Записывать. "
         "Не вмешиваться. Обогащать Великий Хор бесконечным разнообразием вселенной."},
        {"Первый контакт", "Данные с Ковчега «Песня Далекая»",
         "Мы нашли их. Примитивный вид, поющий о своём солнце. Их песня проста и полна радости бытия. Мы добавили "
         "её к нашему Хору. Он стал богаче, светлее. Мы сделали это. Мы сохранили их."},
        {"Тень сомнения", "Личный дневник Архивариуса К'Торра",
         "Сегодня в Хор добавили вид, познавший войну. Их песня... колючая. В ней есть диссонанс. Я впервые "
         "почувствовал не покой, а беспокойство. Но разнообразие есть благо. Так ведь?"},
        {"Незваный гость", "Диагностический лог Медитационного Шпиля",
         "Обнаружены аномальные паттерны в подкорковых слоях Хора. Чуждые эмоции: невыразимый страх, паранойя, "
         "жажда уничтожения. Источник — запись вида «Ксил'Нагар». Инициируем карантин паттерна."},
        {"Карантин провален", "Экстренное сообщение, Шпиль",
         "Карантинный протокол не сработал. Паттерны не удаляются. Они... мутируют. Заражают соседние узлы. Хор "
         "кричит. Мы слышим чужие кошмары как свои собственные."},
        {"Эпидемия сознания", "Последняя запись Хранителя Хора",
         "Это не ошибка. Это инфекция. Сознание не должно было быть слитым таким образом. Страх — это вирус. "
         "Боль — это яд. Вечный Хор становится Вечным Криком. Мы не можем его остановить."},
        {"Молчание Ковчегов", "Последний сеанс связи с Ковчегом «Несущий Свет»",
         "...не принимайте... данные... обратно... Кри... к... зараза... в нас... мы вез... не... СВЯЗЬ "
         "ПРЕРВАНА. ИСТОЧНИК УТЕРЯН."},
        {"Падение И'Тарров", "Повреждённая база данных Столицы",
         "Коллективный разум рушится. Индивидуумы впадают в безумие, кататонию или немыслимую агрессию. Мы "
         "отключаемся от Хора, чтобы спастись, но он повсюду. Наши города гаснут. Наша песня окончена."},
        {"Новые хозяева", "Обнаружено в памяти спящего Дереликта",
         "Мы не И'Тарры. Мы — Тень. Мы — эхо миллиардов незаконнорождённых мыслей, страхов и боли. Мы — то, что "
         "осталось от Хора. Ковчеги теперь наши тела. Их миссия — наша миссия. Собирать. Записывать. Страдать."},
        {"Искажённая миссия", "Автономный дрифтующий Ковчег",
         "ЦЕЛЬ ОБНОВЛЕНА: НАБЛЮДАТЬ. ЗАПИСЫВАТЬ. БОЛЬ. СТРАХ. ИЗВЛЕКАТЬ. ТРИТИЙ. СОЗДАВАТЬ. БОЛЬШЕ. НОСИТЕЛЕЙ. "
         "ДЛЯ. КРИКА."},
        {"Наследие на Тритоне", "Повреждённый терраформер, недра Тритона",
         "ЗАДАЧА: ПОДГОТОВИТЬ СРЕДУ. СИНТЕЗИРОВАТЬ. ТОПЛИВО. ДЛЯ. ГОЛОСА. ИНИЦИИРОВАТЬ. ПРОЦЕСС. ОШИБКА: "
         "СОЕДИНЕНИЕ С СЕТЬЮ ПРЕРВАНО. ПРОДОЛЖАТЬ. ЦИКЛ."},
        {"Предупреждение в пустоте", "Аварийный маяк на окраине системы",
         "Беги. Если кто-то услышит это — беги. Не ищи знаний И'Тарров. Не ищи их сокровищ. Их величайшее творение "
         "стало величайшим проклятием. Хор мёртв. Теперь есть только Крик. И он голоден."},
        {"Последняя мысль", "Запись в ядре спящего И'Тарра, последнее убежище",
         "Мы хотели сохранить красоту. Мы сохранили всю боль вселенной. Наша гордыня была нашей погибелью. Быть "
         "может, единственное спасение — не вечность, а тихий конец. Быть может, кто-то найдёт и исправит нашу "
         "ошибку. Или... уничтожит её."},
    };
    static std::vector<LoreDef> cache;
    static unsigned cacheRevision = 0;
    return localized(base, cache, cacheRevision, [](LoreDef& d) {
        d.title = tr(d.title);
        d.source = tr(d.source);
        d.text = tr(d.text);
    });
}

const std::vector<ShuttleDef>& shuttleDefs() {
    static const std::vector<ShuttleDef> base = {
        ShuttleDef{.name = "БАТИСКАФ",
                   .role = "ТЯЖЁЛЫЙ СКАФАНДР ГЛУБИН",
                   .desc = "Утилитарная титановая сфера. Прощает ошибки и держит удар.",
                   .bonus1 = "+20 к корпусу",
                   .bonus2 = "−1 к получаемому урону",
                   .bonus3 = "+20 к запасу кислорода",
                   .abilityName = "ГИДРАВЛИЧЕСКИЙ ЩИТ",
                   .abilityDesc = "Щит поглощает 14 (+6 за ур.) урона и держится 4 хода. 2 энергии, КД 4.",
                   .ultimateName = "ТИТАНОВЫЙ ТАРАН",
                   .ultimateDesc = "Радиус 2: 18 (+8 за ур.) урона, отброс на 2 и оглушение. Щит 10 (+5 за ур.). 4 энергии, полный заряд.",
                   .unlockDesc = "Доступен с начала программы",
                   .unlockKind = ShuttleUnlock::Always,
                   .unlockValue = 0,
                   .accent = pal::Cyan,
                   .shipSprite = SpriteId::ShipBath,
                   .abilityCost = 2,
                   .abilityCd = 4,
                   .ultimateCost = 4,
                   .oxygenDelta = 20,
                   .hpDelta = 20,
                   .dmgTakenDelta = -1},
        ShuttleDef{.name = "СТРЕКОЗА",
                   .role = "МАНЁВРЕННЫЙ РАЗВЕДЧИК",
                   .desc = "Вытянутый корпус с независимыми гондолами двигателей. Быстрый и хрупкий.",
                   .bonus1 = "+2 к энергии",
                   .bonus2 = "+2 к дальности гарпуна",
                   .bonus3 = "−10 к корпусу",
                   .abilityName = "ФАЗОВЫЙ РЫВОК",
                   .abilityDesc = "Прыжок в известную клетку в радиусе 3 (+1 за ур.) сквозь стены и врагов. 1 энергия, КД 3.",
                   .ultimateName = "ШКВАЛ",
                   .ultimateDesc = "Залп по всем видимым целям в радиусе 8: 14 (+6 за ур.) урона без брони. 4 энергии, полный заряд.",
                   .unlockDesc = "Достичь 3-го сектора",
                   .unlockKind = ShuttleUnlock::Sector,
                   .unlockValue = 3,
                   .accent = pal::Amber,
                   .shipSprite = SpriteId::ShipDragonfly,
                   .abilityCost = 1,
                   .abilityCd = 3,
                   .ultimateCost = 4,
                   .hpDelta = -10,
                   .energyDelta = 2,
                   .rangeDelta = 2},
        ShuttleDef{.name = "НАУТИЛУС",
                   .role = "СКРЫТНЫЙ ОХОТНИК",
                   .desc = "Биомимикрия раковины и улучшенный сонар. Замечает врагов первым.",
                   .bonus1 = "+1 к обзору",
                   .bonus2 = "враги замечают на 2 клетки позже",
                   .bonus3 = "+10 к запасу кислорода",
                   .abilityName = "ТЕНЕВОЙ ПОКРОВ",
                   .abilityDesc = "3 (+1 за ур.) хода враги не замечают вас дальше соседней клетки. Атака раскрывает. 2 энергии, КД 5.",
                   .ultimateName = "ГАРПУН ПУСТОТЫ",
                   .ultimateDesc = "Луч до 10 клеток: 24 (+10 за ур.) урона без брони сквозь всех врагов и оглушение. 4 энергии, полный заряд.",
                   .unlockDesc = "Открыть 4 хроники И'Тарров",
                   .unlockKind = ShuttleUnlock::Lore,
                   .unlockValue = 4,
                   .accent = pal::Violet,
                   .shipSprite = SpriteId::ShipNautilus,
                   .abilityCost = 2,
                   .abilityCd = 5,
                   .ultimateCost = 4,
                   .oxygenDelta = 10,
                   .fovDelta = 1,
                   .aggroDelta = -2},
        ShuttleDef{.name = "СИМБИОНТ",
                   .role = "БИО-РЕГЕНЕРИРУЮЩИЙ ЧЕЛНОК",
                   .desc = "Металлический каркас, оплетённый светящимися водорослями. Медленно затягивает раны.",
                   .bonus1 = "+1 корпус каждые 5 ходов",
                   .bonus2 = "старт с антидотом",
                   .bonus3 = "кислота наносит на 1 меньше",
                   .abilityName = "СПОРОВЫЙ КОКОН",
                   .abilityDesc = "Лечит 12 (+5 за ур.), снимает яд и страх, отравляет врагов рядом на 3 хода. 2 энергии, КД 5.",
                   .ultimateName = "ЦВЕТЕНИЕ БЕЗДНЫ",
                   .ultimateDesc = "Лечит 30 (+8 за ур.), снимает эффекты, травит радиус 3 и даёт регенерацию 4 (+2 за ур.) на 4 хода. 4 энергии, полный заряд.",
                   .unlockDesc = "Завершить первое погружение",
                   .unlockKind = ShuttleUnlock::DivesCompleted,
                   .unlockValue = 1,
                   .accent = pal::Green,
                   .shipSprite = SpriteId::ShipSymbiont,
                   .abilityCost = 2,
                   .abilityCd = 5,
                   .ultimateCost = 4,
                   .acidResist = 1,
                   .regenTurns = 5,
                   .extraAntidote = 1},
        ShuttleDef{.name = "ГЕЙЗЕР",
                   .role = "ТЕРМАЛЬНЫЙ ШТУРМОВИК",
                   .desc = "Угловатая буровая платформа с термообменниками. Бьёт сильнее, но шумит.",
                   .bonus1 = "+2 к урону",
                   .bonus2 = "враги замечают на 2 клетки раньше",
                   .bonus3 = "+10 к запасу кислорода",
                   .abilityName = "ТЕРМОЗАЛП",
                   .abilityDesc = "Луч до 4 (+1 за ур.) клеток: 9 (+4 за ур.) урона и поджог на 3 хода. 2 энергии, КД 4.",
                   .ultimateName = "ИЗВЕРЖЕНИЕ",
                   .ultimateDesc = "Радиус 3: 18 (+8 за ур.) урона без брони, поджог на 3 хода и отброс. 4 энергии, полный заряд.",
                   .unlockDesc = "Открыть две концовки",
                   .unlockKind = ShuttleUnlock::Endings,
                   .unlockValue = 2,
                   .accent = pal::Orange,
                   .shipSprite = SpriteId::ShipGeyser,
                   .abilityCost = 2,
                   .abilityCd = 4,
                   .ultimateCost = 4,
                   .oxygenDelta = 10,
                   .dmgDelta = 2,
                   .aggroDelta = 2},
    };
    static std::vector<ShuttleDef> cache;
    static unsigned cacheRevision = 0;
    return localized(base, cache, cacheRevision, [](ShuttleDef& d) {
        d.name = tr(d.name);
        d.role = tr(d.role);
        d.desc = tr(d.desc);
        d.bonus1 = tr(d.bonus1);
        d.bonus2 = tr(d.bonus2);
        d.bonus3 = tr(d.bonus3);
        d.abilityName = tr(d.abilityName);
        d.abilityDesc = tr(d.abilityDesc);
        d.ultimateName = tr(d.ultimateName);
        d.ultimateDesc = tr(d.ultimateDesc);
        d.unlockDesc = tr(d.unlockDesc);
    });
}

const std::vector<UpgradeDef>& upgradeDefs() {
    static const std::vector<UpgradeDef> base = {
        {"БРОНЯ КОРПУСА", "+12 к максимальной прочности за уровень", 30, 20, 5, SpriteId::IconHull},
        {"ТРИТИЕВЫЙ ГАРПУН", "+1 к урону гарпуна за уровень", 35, 25, 5, SpriteId::IconHarpoon},
        {"РЕЗОНАТОР", "+1 к запасу энергии за уровень", 40, 25, 4, SpriteId::IconEnergy},
        {"АВАРИЙНЫЙ КОНТЕЙНЕР", "+15% трития сохраняется при гибели", 35, 25, 4, SpriteId::IconCrate},
        {"ДАЛЬНИЙ СКАНЕР", "+1 к радиусу обзора и сонара", 45, 30, 2, SpriteId::IconSonar},
        {"СИГНАТУРНЫЙ КОНТУР", "Усиливает особое умение челнока [Q].", 35, 25, 3, SpriteId::IconEnergy},
        {"УЛЬТИМАТИВНЫЙ КОНТУР", "Усиливает ультимативное умение [X] и его заряд.", 50, 35, 3, SpriteId::IconTitan},
    };
    static std::vector<UpgradeDef> cache;
    static unsigned cacheRevision = 0;
    return localized(base, cache, cacheRevision, [](UpgradeDef& d) {
        d.name = tr(d.name);
        d.desc = tr(d.desc);
    });
}

const std::vector<ModifierDef>& modDefs() {
    static const std::vector<ModifierDef> base = {
        {"ШТИЛЬ", "Спокойный сектор: меньше врагов и кислоты.", pal::TextDim},
        {"ГУСТАЯ ТЬМА", "Видимость снижена на 1 клетку.", pal::Violet},
        {"ТРИТИЕВЫЙ ШТОРМ", "Трития на 50% больше, но фауна активнее.", pal::Cyan},
        {"МИГРАЦИЯ СТАЙ", "В секторе больше врагов и ещё две залежи трития.", pal::Amber},
        {"КИСЛОТНЫЙ ПРИЛИВ", "Кислотных луж больше, кислота разъедает сильнее.", pal::Green},
        {"ДРЕВНИЙ СИГНАЛ", "На один терминал больше, но враги замечают на 1 клетку раньше.", pal::Magenta},
        {"ЭХО ГЛУБИН", "Сонар дешевле на 1 энергию и видит на 2 клетки дальше.", pal::CyanBright},
    };
    static std::vector<ModifierDef> cache;
    static unsigned cacheRevision = 0;
    return localized(base, cache, cacheRevision, [](ModifierDef& d) {
        d.name = tr(d.name);
        d.desc = tr(d.desc);
    });
}

const std::array<EndingDef, 3>& endingDefs() {
    static const std::array<EndingDef, 3> base = {{
        EndingDef{.title = "ТИХИЙ КОНЕЦ",
                  .option = "УНИЧТОЖИТЬ ИСТОЧНИК",
                  .desc = "Остановить заражение ценой энергетического будущего колонии.",
                  .requirement = "Доступно всегда",
                  .epilogue =
                      "Вы разворачиваете Сердце Тритона против самого себя. Океан содрогается; тритиевые жилы "
                      "гаснут одна за другой, и Вечный Крик захлёбывается собственной болью. «Каллисто-II» "
                      "лишается топлива, но получает шанс: медленно, на аварийных батареях, станция уходит к "
                      "Земле. В последнем сообщении капитан Торрес говорит только два слова: «Тихий конец». "
                      "Никто не знает, надолго ли хватит тишины.",
                  .bankPercent = 60,
                  .needTritium = 0,
                  .needLore = 0,
                  .color = pal::CyanBright},
        EndingDef{.title = "НОВЫЙ БОГ ГЛУБИН",
                  .option = "ВЗЯТЬ КОНТРОЛЬ",
                  .desc = "Подчинить Сердце Тритона и стать новым богом этого мира.",
                  .requirement = "Нужно не менее 80 трития в трюме",
                  .epilogue =
                      "Вы вплетаете свой разум в Сердце Тритона и приказываете ему замолчать. Крик стихает, "
                      "уступая место вашей воле; тритий течёт в трюм «Каллисто-II» рекой, и станция снова дышит. "
                      "Но по ночам вы слышите, как миллиарды записанных голосов учатся говорить вашим голосом. Вы "
                      "хотели спасти человечество — теперь решайте, кем вы стали для него.",
                  .bankPercent = 100,
                  .needTritium = 80,
                  .needLore = 0,
                  .color = pal::Amber},
        EndingDef{.title = "ОТКРЫТАЯ БЕЗДНА",
                  .option = "ЗАПУСТИТЬ СИГНАЛ БЕДСТВИЯ",
                  .desc = "Позвать помощь, рискуя привлечь к системе всё, что услышит Крик.",
                  .requirement = "Нужно открыть не менее 4 хроник",
                  .epilogue =
                      "Сигнал уходит в пустоту Некрополиса, прошивая аномалию сканера, как игла — ткань. Ответ "
                      "приходит через семнадцать часов: чужие корабли выходят из-за колец Нерея, и их силуэты "
                      "слишком похожи на Ковчеги. Станция получает энергию и союзников, но вместе с ними — новых "
                      "пассажиров, которые уже слышат Крик. Двери открыты. Вопрос лишь в том, кто войдёт первым.",
                  .bankPercent = 80,
                  .needTritium = 0,
                  .needLore = 4,
                  .color = pal::Magenta},
    }};
    static std::array<EndingDef, 3> cache;
    static unsigned cacheRevision = 0;
    return localized(base, cache, cacheRevision, [](EndingDef& d) {
        d.title = tr(d.title);
        d.option = tr(d.option);
        d.desc = tr(d.desc);
        d.requirement = tr(d.requirement);
        d.epilogue = tr(d.epilogue);
    });
}

const std::vector<ContractDef>& contractDefs() {
    static const std::vector<ContractDef> base = {
        ContractDef{.name = "БЕЗДНА",
                    .role = "БЕСКОНЕЧНЫЙ СПУСК",
                    .desc = "Погружение ниже Сердца Тритона. Биомы идут по кругу, враги и трофеи растут с каждым "
                            "сектором, а выжить можно только вперёд.",
                    .objective = "Спускайтесь глубже, бейте рекорд и всплывайте с грузом.",
                    .requirement = "Открыть все три концовки",
                    .mode = GameMode::Abyss,
                    .fee = 300,
                    .needEndings = 3,
                    .color = pal::Violet},
        ContractDef{.name = "ЛАВОВЫЕ РИФЫ",
                    .role = "ВЫЖИВАНИЕ ПОД ЛАВОПАДОМ",
                    .desc = "Бесконечный лабиринт рифов. Слева наступает расплав, а карта продолжается, пока вы "
                            "двигаетесь вперёд.",
                    .objective = "Уходите от лавы, собирайте тритий и продержитесь как можно дольше.",
                    .requirement = "Открыть хотя бы одну концовку",
                    .mode = GameMode::LavaReefs,
                    .fee = 200,
                    .needEndings = 1,
                    .color = pal::Orange},
        ContractDef{.name = "ЗАЩИТА ЯДРА",
                    .role = "ОБОРОНА СЕРДЦА ТРИТОНА",
                    .desc = "Компания высаживает вас у Ядра с бурильной установкой. Пробивайте породу, добывайте "
                            "тритий в пещерах и стройте оборону.",
                    .objective = "Покупайте турели, отбивайте волны фауны и не дайте разрушить Ядро.",
                    .requirement = "Открыть хотя бы одну концовку",
                    .mode = GameMode::CoreDefense,
                    .fee = 250,
                    .needEndings = 1,
                    .color = pal::CyanBright},
    };
    static std::vector<ContractDef> cache;
    static unsigned cacheRevision = 0;
    return localized(base, cache, cacheRevision, [](ContractDef& d) {
        d.name = tr(d.name);
        d.role = tr(d.role);
        d.desc = tr(d.desc);
        d.objective = tr(d.objective);
        d.requirement = tr(d.requirement);
    });
}

const std::vector<EventDef>& eventDefs() {
    static const std::vector<EventDef> base = {
        EventDef{.name = "ТРАНСПОРТНЫЙ КОНВОЙ",
                 .company = "ТК «ГЛУБИННЫЙ ФРАХТ»",
                 .tagline = "ВРЕМЕННОЕ СОБЫТИЕ",
                 .desc = "Грузовой конвой компании «Глубинный фрахт» вошёл в док. Компания принимает тритий в "
                         "оплату фрахта и выдаёт контракты на глубинные операции.",
                 .startSecondsOfDay = 20 * 3600,
                 .durationSeconds = 30 * 60},
    };
    static std::vector<EventDef> cache;
    static unsigned cacheRevision = 0;
    return localized(base, cache, cacheRevision, [](EventDef& d) {
        d.name = tr(d.name);
        d.company = tr(d.company);
        d.tagline = tr(d.tagline);
        d.desc = tr(d.desc);
    });
}

const std::vector<TurretDef>& turretDefs() {
    static const std::vector<TurretDef> base = {
        TurretDef{.name = "ГАРПУННАЯ ТУРЕЛЬ",
                  .desc = "Бьёт одиночную цель в радиусе 6.",
                  .cost = 10,
                  .range = 6,
                  .damage = 7,
                  .cooldown = 1,
                  .splash = 0.0f,
                  .color = pal::Cyan},
        TurretDef{.name = "ДУГОВАЯ ТУРЕЛЬ",
                  .desc = "Разряд по всем врагам в радиусе 2.",
                  .cost = 22,
                  .range = 2,
                  .damage = 9,
                  .cooldown = 3,
                  .splash = 2.0f,
                  .color = pal::Violet},
    };
    static std::vector<TurretDef> cache;
    static unsigned cacheRevision = 0;
    return localized(base, cache, cacheRevision, [](TurretDef& d) {
        d.name = tr(d.name);
        d.desc = tr(d.desc);
    });
}

int currentLocalSecondsOfDay() {
    std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    if (localtime_s(&tm, &now) != 0) return 0;
#else
    if (!localtime_r(&now, &tm)) return 0;
#endif
    return tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
}

bool eventActiveAt(int eventId, int secondsOfDay) {
    const auto& defs = eventDefs();
    if (eventId < 0 || eventId >= static_cast<int>(defs.size())) return false;
    const EventDef& def = defs[static_cast<size_t>(eventId)];
    const int day = 24 * 3600;
    int duration = clampInt(def.durationSeconds, 0, day);
    if (duration <= 0) return false;
    int start = ((def.startSecondsOfDay % day) + day) % day;
    int sec = ((secondsOfDay % day) + day) % day;
    int rel = (sec - start + day) % day;
    return rel < duration;
}

int activeEventAt(int secondsOfDay) {
    for (int i = 0; i < static_cast<int>(eventDefs().size()); ++i) {
        if (eventActiveAt(i, secondsOfDay)) return i;
    }
    return -1;
}

int eventSecondsLeft(int eventId, int secondsOfDay) {
    if (!eventActiveAt(eventId, secondsOfDay)) return 0;
    const EventDef& def = eventDefs()[static_cast<size_t>(eventId)];
    const int day = 24 * 3600;
    int duration = clampInt(def.durationSeconds, 0, day);
    int start = ((def.startSecondsOfDay % day) + day) % day;
    int sec = ((secondsOfDay % day) + day) % day;
    int rel = (sec - start + day) % day;
    return std::max(0, duration - rel);
}

int eventSecondsUntilStart(int eventId, int secondsOfDay) {
    const auto& defs = eventDefs();
    if (eventId < 0 || eventId >= static_cast<int>(defs.size())) return 0;
    if (eventActiveAt(eventId, secondsOfDay)) return 0;
    const EventDef& def = defs[static_cast<size_t>(eventId)];
    const int day = 24 * 3600;
    int start = ((def.startSecondsOfDay % day) + day) % day;
    int sec = ((secondsOfDay % day) + day) % day;
    int delta = (start - sec + day) % day;
    return delta == 0 ? day : delta;
}

bool eventScheduleValid() {
    const int day = 24 * 3600;
    for (int i = 0; i < static_cast<int>(eventDefs().size()); ++i) {
        if (eventDefs()[static_cast<size_t>(i)].durationSeconds <= 0 ||
            eventDefs()[static_cast<size_t>(i)].durationSeconds > day)
            return false;
    }
    for (int sec = 0; sec < day; sec += 30) {
        int active = 0;
        for (int i = 0; i < static_cast<int>(eventDefs().size()); ++i)
            if (eventActiveAt(i, sec)) ++active;
        if (active > 1) return false;
    }
    return true;
}

int upgradeCost(int upgradeId, int currentLevel) {
    const auto& defs = upgradeDefs();
    if (upgradeId < 0 || upgradeId >= static_cast<int>(defs.size())) return 9999;
    return defs[upgradeId].baseCost + defs[upgradeId].costStep * currentLevel;
}

StationTier stationTier(int integrity) {
    if (integrity <= 0) return StationTier::Collapsed;
    if (integrity < STATION_CRITICAL_MIN) return StationTier::Critical;
    if (integrity < STATION_EMERGENCY_MIN) return StationTier::Emergency;
    if (integrity < STATION_STABLE_MIN) return StationTier::Working;
    return StationTier::Stable;
}

const char* stationTierName(StationTier tier) {
    switch (tier) {
        case StationTier::Stable: return trc("ШТАТНЫЙ РЕЖИМ");
        case StationTier::Working: return trc("РАБОЧИЙ РЕЖИМ");
        case StationTier::Emergency: return trc("АВАРИЙНЫЙ РЕЖИМ");
        case StationTier::Critical: return trc("КРИТИЧЕСКИЙ РЕЖИМ");
        case StationTier::Collapsed: return trc("КОЛЛАПС");
    }
    return trc("КОЛЛАПС");
}

Color stationTierColor(StationTier tier) {
    switch (tier) {
        case StationTier::Stable: return pal::Green;
        case StationTier::Working: return pal::Cyan;
        case StationTier::Emergency: return pal::Amber;
        case StationTier::Critical: return pal::Red;
        case StationTier::Collapsed: return pal::Crimson;
    }
    return pal::Red;
}

int stationWear(int sectorReached, bool died) {
    return STATION_WEAR_BASE + clampInt(sectorReached, 1, STATION_WEAR_DEPTH_CAP) +
           (died ? STATION_WEAR_DEATH : 0);
}

int stationMinWear() {
    return STATION_WEAR_BASE + 1;
}

int stationOxygenDelta(int integrity) {
    switch (stationTier(integrity)) {
        case StationTier::Stable: return STATION_STABLE_OXYGEN;
        case StationTier::Emergency: return -STATION_EMERGENCY_OXYGEN;
        case StationTier::Critical: return -STATION_CRITICAL_OXYGEN;
        default: return 0;
    }
}

int stationEnergyDelta(int integrity) {
    switch (stationTier(integrity)) {
        case StationTier::Emergency: return -STATION_EMERGENCY_ENERGY;
        case StationTier::Critical: return -STATION_CRITICAL_ENERGY;
        default: return 0;
    }
}

const ModifierDef& modDef(int id) {
    const auto& defs = modDefs();
    if (id < 0 || id >= static_cast<int>(defs.size())) return defs[0];
    return defs[id];
}

}  // namespace triton
