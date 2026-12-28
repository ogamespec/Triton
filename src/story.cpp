#include "story.h"

#include "events.h"
#include "save.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace triton {

namespace {

constexpr int SECONDS_PER_DAY = 24 * 3600;

std::vector<std::string> splitText(const std::string& text, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : text) {
        if (c == sep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    out.push_back(cur);
    return out;
}

long long toNumber(const std::string& s, long long fallback = 0) {
    if (s.empty()) return fallback;
    char* end = nullptr;
    const long long v = std::strtoll(s.c_str(), &end, 10);
    if (end == s.c_str()) return fallback;
    return v;
}

unsigned long long toUNumber(const std::string& s, unsigned long long fallback = 0) {
    if (s.empty()) return fallback;
    char* end = nullptr;
    const unsigned long long v = std::strtoull(s.c_str(), &end, 10);
    if (end == s.c_str()) return fallback;
    return v;
}

std::vector<int> parseNumberList(const std::string& s) {
    std::vector<int> out;
    for (const std::string& part : splitText(s, ',')) out.push_back(static_cast<int>(toNumber(part, 0)));
    return out;
}

std::vector<long long> parseLongList(const std::string& s) {
    std::vector<long long> out;
    for (const std::string& part : splitText(s, ',')) out.push_back(toNumber(part, 0));
    return out;
}

std::string joinNumbers(const int* values, int count) {
    std::string out;
    for (int i = 0; i < count; ++i) {
        if (i > 0) out.push_back(',');
        out += std::to_string(values[i]);
    }
    return out;
}

// Localized copies of the event text tables, rebuilt when the language changes.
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

std::string clockText(int secondsOfDay) {
    const int sec = ((secondsOfDay % SECONDS_PER_DAY) + SECONDS_PER_DAY) % SECONDS_PER_DAY;
    return fmt("%02d:%02d", sec / 3600, (sec / 60) % 60);
}

std::vector<StoryEventDef> makeStoryEventDefs() {
    std::vector<StoryEventDef> v;
    auto add = [&](const char* id, const char* name, const char* subtitle, const char* world, const char* desc,
                   const char* rules, const char* reward, const char* art, int r, int g, int b, int br, int bg,
                   int bb, int r2, int g2, int b2) {
        StoryEventDef d;
        d.id = id;
        d.name = name;
        d.subtitle = subtitle;
        d.world = world;
        d.desc = desc;
        d.rules = rules;
        d.reward = reward;
        d.art = art;
        d.accent = rgba(r, g, b);
        d.backdrop = rgba(br, bg, bb);
        d.accent2 = rgba(r2, g2, b2);
        v.push_back(d);
    };

    add("white_noise", "БЕЛЫЙ ШУМ", "ОКНО СКАНЕРА", "ОРБИТА · СКАНЕРНЫЙ ПОСТ",
        "Фоновое излучение системы годами скрывает Тритон от дальних сканеров. Иногда шум складывается в «окно», "
        "и станция видит контакты. Сканер не лжёт — он просто не говорит, что именно видит.",
        "На радаре 6–7 контактов и 3 пробы. Проба вскрывает контакт: частота Стражей, маяк «Каллисто», обломок "
        "ковчега, ледяная глыба или ложное эхо. Можно слушать шум или закончить в любой момент.",
        "Верный контакт: +1 Сигнал (до 5). Ложное эхо: «Ложный маяк» на следующее погружение. «Слушать шум»: "
        "+1 Созвучие. «Ясный горизонт»: +2 к радиусу сонара на следующее погружение.",
        "01_white_noise", 79, 227, 242, 4, 18, 26, 201, 216, 232);
    add("asteroid_belt", "ПОЯС ОСКОЛКОВ", "ШРАПНЕЛЬНЫЙ ШТОРМ", "ОРБИТА · ПОЯС ОСКОЛКОВ",
        "Пояс — останки луны, разбитой катаклизмом: лёд, камень и керамико-металлические сплавы. Когда шрапнель "
        "идёт волнами, в поясе открывается рабочее окно — достаточно узкое, чтобы вынести керамику.",
        "Выбор прорези: «Тихий край», «Сердце пояса» или «Старый шов». Тайловый рейд с модификатором ШРАПНЕЛЬ: "
        "залп бьёт по отмеченной области 2×2 через ход. Вынесите минимум три керамические жилы и дойдите до шлюза.",
        "Керамика за каждую вынесенную жилу. На «Старом шве» — шанс найти обломок с маяком «Каллисто» (+1 Сигнал).",
        "02_asteroid_belt", 127, 216, 255, 3, 6, 14, 184, 199, 224);
    add("guardians", "СТРАЖИ", "ДИАЛОГ С РЕЛИКТОМ", "ОРБИТА · ГЛЫБЫ СТРАЖЕЙ",
        "Две глыбы с туннелями, слишком ровными для природы: «Немой» и «Поющий». Внутри — обломки ковчегов-семян, "
        "их охрана жива. Снаружи они не атакуют, пока ты не ответишь неправильно.",
        "Повтори последовательность из 4–6 тонов клавишами 1–6 или кликами. Ошибка сбрасывает часть "
        "последовательности. После контакта — выбор: «Спросить», «Спеть» (Созвучие 2+), «Взять» или «Уйти».",
        "Ключ Стража. «Спросить»: +1 Сигнал. «Спеть»: +1 Созвучие и скрытая запись. «Взять»: бой с двумя "
        "варденами и испорченное доверие. Первый Страж доступен сразу, второй — после первого ключа и начала «Каллисто».",
        "03_guardians", 255, 217, 138, 3, 6, 14, 79, 227, 242);
    add("callisto", "«КАЛЛИСТО»: ПОСЛЕДНИЙ ПОЛЁТ", "ТРИ ФРАГМЕНТА ЖУРНАЛА", "ОРБИТА · ОБЛОМКИ «КАЛЛИСТО»",
        "«Каллисто» ушёл к Тритону восемь лет назад и не вернулся. Последние сорок часов журнала оборвались на "
        "«пении в глубинах» и «пробуждении света». Ты идёшь по следу: сначала курс, потом борт, потом голос.",
        "Три вылета: «Курс», «Последний сеанс» и «Пробуждение света». Перед вылетом выберите подход: «тихо» — "
        "дольше и безопаснее, «напрямик» — быстрее, но можно разбудить охрану. На третьем вылете выберите адресата данных.",
        "Часть Журнала «Каллисто» за каждый вылет. Первый вылет даёт модуль «Аварийный маяк «Каллисто»». "
        "Адресат данных определит решения Совета и ветки финала.",
        "04_callisto", 127, 216, 255, 3, 6, 14, 224, 68, 46);
    add("dancing_moons", "ТАНЦУЮЩИЕ ЛУНЫ", "ЛУННОЕ ТЕЧЕНИЕ", "ТРИТОН · ПРИЛИВНЫЕ ЗАЛЫ",
        "Две луны Нерея в резонансе гонят по океану «призрачные приливы» — волны, которые чувствуешь давлением и "
        "течением. В этот час волну можно поймать и заставить работать.",
        "Короткий спуск с модификатором ЛУННОЕ ТЕЧЕНИЕ: каждые 4 хода всё в зале сдвигает на клетку. Направление "
        "меняется по часовой стрелке и показано на HUD. Лунные желоба открыты только в свою фазу — активируйте их и "
        "дойдите до разлома.",
        "1–2 заряда Прилива: один за рейд, второй — за все три жёлоба. Прилив тратится в «Великом отливе» и финале.",
        "05_dancing_moons", 79, 227, 242, 4, 18, 26, 201, 216, 232);
    add("great_ebb", "ВЕЛИКИЙ ОТЛИВ", "ОБНАЖЁННОЕ ДНО", "ТРИТОН · ЗАЛЫ ОТЛИВА",
        "У Тритона нет суши, но есть приливы. Час великого отлива обнажает древние залы и затонувшие ковчеги. "
        "В одном из залов лежит Некротический кит — мёртвое существо, которое двигает чужая энергия.",
        "Короткий спуск с модификатором ОТЛИВ: 40 ходов до возврата воды. Прилив на старте (+1 Прилив) даёт +10 "
        "ходов и открывает центральный свод; Лунный резец делает то же без траты Прилива. Разделка туши кита может "
        "его разбудить. Успейте дойти до разлома.",
        "Тритий и керамика из сухих залов. Образец Некротического кита при победе над ним — отдельная строка Совета.",
        "06_great_ebb", 79, 227, 242, 4, 18, 26, 184, 224, 200);
    add("song_in_depths", "ПЕСНЯ В ГЛУБИНАХ", "ПЕРЕХВАТ СИГНАЛА", "«ЯКОРЬ» · АКУСТИЧЕСКИЙ ПОСТ",
        "В глубинах слышен сигнал — не течение и не фауна. Станция перехватывает его слоями: шум, голоса, имена, "
        "зов. Слушать — единственный способ понять, что случилось с «Каллисто» и что такое Хор.",
        "Сеанс из четырёх слоёв; после любого слоя можно остановиться и «заглушить» сигнал. «Шум» — подсказка. "
        "«Голоса» — +1 Созвучие. «Имена» — +1 Сигнал и +1 Созвучие. «Зов» — +2 Созвучия и реликвия. При журнале "
        "«Каллисто» на слоях 2–4 доступно «Ответить».",
        "Созвучие, Сигнал, полевая запись и реликвия «Поющий кристалл» на слое «Зов». Зов оставляет «Шёпот» на "
        "следующее погружение.",
        "07_song_in_depths", 79, 227, 242, 4, 18, 26, 139, 123, 216);
    add("quarantine", "КАРАНТИННЫЙ ПРОТОКОЛ", "УГРОЗА НА СТАНЦИИ", "«КАЛЛИСТО-II» · ВЕНТИЛЯЦИЯ",
        "Первый Хор заразился чужой песней и стал Криком. Хор — не только песня, но и инфекция. Карантин — "
        "проверка того, кто на станции ещё принимает решения.",
        "Созвучие 4+: на плане станции три очага. «Заглушить» — 2 антидота и 1 Лёд: Созвучие −2. «Выжечь» — "
        "станция теряет целостность, Созвучие −3. «Спуститься в очаг» — рейд к трём поющим узлам: успех даёт "
        "Созвучие −3, провал — +1 Созвучие и урон станции.",
        "Пока тревога не снята, каждое погружение получает «Шёпот». При Созвучии 5 станция дополнительно теряет "
        "целостность за каждый спуск.",
        "08_quarantine_protocol", 139, 123, 216, 4, 18, 26, 79, 227, 242);
    add("council", "СОВЕТ «КАЛЛИСТО-II»", "ЗАСЕДАНИЕ ШТАБА", "ОРБИТАЛЬНОЕ ЯДРО · ЗАЛ СОВЕТА",
        "«Каллисто-II» — не монолит, а скопище модулей. Главный ресурс станции — люди, которые ещё разговаривают "
        "друг с другом. Повестка: оранжерея, воздух, док, чужие данные, беженцы, совесть.",
        "Заседание из 2–3 пунктов повестки; часть зависит от нитей и решений. Каждый пункт — выбор из 2–4 "
        "вариантов с немедленной ценой и отложенным следствием, которое всплывёт позже.",
        "Ресурсы превращаются в целостность станции, кислород, антидоты и флаги финала. Старые решения остаются "
        "в журнале Совета.",
        "09_callisto_council", 255, 217, 138, 4, 18, 26, 79, 227, 242);
    add("nerey_rings", "КОЛЬЦА НЕРЕЯ", "ЛЕДЯНЫЕ КОЛЬЦА", "ОРБИТА · КОЛЬЦА НЕРЕЯ",
        "Кольца Нерея — обломки ледяных лун, богатые органикой и тритием. Полезны только узкие «окна» между "
        "льдинами; шторм в атмосфере гиганта меняет их быстрее любого прогноза.",
        "Экран-планировщик: три дуги — внешняя, средняя, внутренняя. Две пробы вскрывают состав и риск шторма. "
        "Выберите дугу и начните промысел: каждый цикл даёт тритий, после каждого цикла — «Ещё цикл» или «Поднять "
        "жатку». Шанс шторма растёт на 10% за цикл.",
        "Тритий, 1–2 Льда Нерея и шанс +1 Сигнал при удачном сканировании. При шторме жатка теряется, часть "
        "добычи сгорает, станция получает урон.",
        "10_nerey_rings", 201, 216, 232, 4, 18, 26, 127, 216, 255);
    add("blind_jump", "СЛЕПОЙ ПРЫЖОК", "КАРТА РУКАВА", "«И'ХАРАН» · НАВИГАЦИОННАЯ РУБКА",
        "Рукав Персея — молодые звёздные скопления, тьма и чужие миры. Путь открывает не двигатель, а «нить» "
        "Стражей и звёздная привязка из журнала «Каллисто»; прыжок слепой, потому что сканеры Некрополиса не видят "
        "дальше собственного шума.",
        "Первый запуск — настройка трёх опор: Свет Люциды, Тень Нерея, Эхо. Ключ Стража даёт две подсказки, Журнал "
        "«Каллисто» — одну, Сигнал 4 — последнюю. Способ прыжка: «По карте» (нужен Ключ, платно), «По слуху» "
        "(Созвучие 3+) или «Наугад» (случайный мир и штраф к старту).",
        "Карта Рукава. После первого успешного прыжка открываются три направления: Иней, Вулканар и Молчание.",
        "11_blind_jump", 177, 140, 255, 7, 3, 19, 232, 228, 255);
    add("glass_garden", "СТЕКЛЯННЫЙ САД", "ТИШИНА ВО ЛЬДУ", "ПЛАНЕТА ИНЕЙ",
        "Иней — океанида под ледяной коркой; внутри — залы ковчега-семени и замороженный Хор. Лёд сохраняет звук: "
        "стоит треснуть — и старая песня просыпается. Снаружи это стеклянный сад, красивый до жути.",
        "Короткий спуск с модификатором ТИШИНА. Шкала «Треск» 0–5: сонар +1, разряд +2, ультиматив +2, термозалп "
        "+2. Каждые два тихих хода «Треск» −1. На 3 просыпаются замёрзшие, на 5 — обвал. Найдите три замёрзших "
        "голоса и дойдите до разлома.",
        "Три замёрзших голоса и выбор на терминале: «Разбудить» (Созвучие 2+) — +2 Созвучия, запись и «Шёпот»; "
        "«Оставить спать» — запись и модуль «Стеклянный колпак».",
        "12_glass_garden", 169, 228, 255, 10, 22, 38, 139, 123, 216);
    add("ash_forge", "ПЕПЕЛЬНАЯ КУЗНЯ", "АВТОМАТИЧЕСКАЯ КУЗНЯ", "ПЛАНЕТА ВУЛКАНАР",
        "Вулканар — вулканическая планета-кузница. Под пеплом — автоматический арсенал ковчега; он всё ещё "
        "штампует детали, хотя заказчиков не осталось. Кузня принимает материалы и поёт на языке, который слышно "
        "только на границе Созвучия.",
        "Экран ковки: рецепты-карточки со стоимостью, слоты «сделано за визит 0/2», индикатор жара. За визит "
        "безопасно ковать два предмета; третья партия будит кузнечных стражей. Можно остановиться.",
        "Модули: Тихий бур, Лунный резец, Осколочная плита; Пепельная заплата для станции. Запретный рецепт "
        "(Созвучие 3+) — реликвия «Пепельный гребень», +1 Созвучие и пробуждение стражей.",
        "13_ash_forge", 255, 154, 60, 26, 14, 8, 224, 68, 46);
    add("silent_colony", "ТИХАЯ КОЛОНИЯ", "НИ ОДНОГО СИГНАЛА", "ПЛАНЕТА МОЛЧАНИЕ",
        "Колония «Молчание» пропала много лет назад: ни маяка, ни тел, ни следов борьбы. Колонисты ушли в тишину, "
        "чтобы Хор их не услышал. Часть ещё жива в укрытиях. Ты можешь включить свет, найти их и решить, что с ними делать.",
        "Короткий спуск с модификатором СВЕТ: по колонии разбросаны узлы питания. Включённый свет открывает "
        "комнаты и даёт воздух, но будит спящих и привлекает охрану. Обесточенные комнаты скрывают «тихие» "
        "записи. Дойдите до центрального терминала.",
        "Выбор судьбы колонии: «Разбудить» (риск зависит от Созвучия и Карантина), «Забрать реактор» (тритий и "
        "ремонт станции) или «Оставить тишину» (записи и уход).",
        "14_silent_colony", 157, 181, 160, 12, 15, 12, 201, 180, 88);
    add("awakening", "ПРОБУЖДЕНИЕ СВЕТА", "ПОСЛЕДНИЙ СЕАНС", "РЕТРАНСЛЯТОР ЛЮЦИДЫ",
        "Последние слова «Каллисто» — «пробуждение света» — не были метафорой. В системе спрятан ретранслятор, "
        "использующий стабильный свет Люциды как несущую; два Стража — его «руки», а журнал экспедиции — ключ. "
        "Первый Хор пытался изолировать себя сам; ретранслятор всё ещё ждёт, кто ответит.",
        "Сборка: выберите несущую — Ключи Стражей, Журнал «Каллисто» или Созвучие. Настройка: повторите "
        "последовательность из двух мелодий Стражей и звёздной привязки; Прилив может отменить одну ошибку. "
        "Затем выбор ветки: ТИШИНА, ОТВЕТ или ДВЕРЬ.",
        "«ТИШИНА» — реликвия «Тихий луч» и очистка Созвучия. «ОТВЕТ» (Созвучие 3+ и Журнал 3) — «Венец Люциды». "
        "«ДВЕРЬ» (Карта Рукава) — «Маяк Рукава». Награда за ветку выдаётся один раз.",
        "15_awakening_light", 255, 233, 176, 19, 16, 23, 255, 247, 224);

    v[0].cooldownSeconds = 3 * 3600;
    v[1].cooldownSeconds = 6 * 3600;
    v[2].cooldownSeconds = 8 * 3600;
    v[3].cooldownSeconds = 12 * 3600;
    v[4].daily = true;
    v[4].startSecondsOfDay = 18 * 3600;
    v[4].durationSeconds = 40 * 60;
    v[5].daily = true;
    v[5].startSecondsOfDay = 6 * 3600;
    v[5].durationSeconds = 40 * 60;
    v[6].cooldownSeconds = 4 * 3600;
    v[7].cooldownSeconds = 0;
    v[8].cooldownSeconds = 8 * 3600;
    v[9].cooldownSeconds = 4 * 3600;
    v[10].cooldownSeconds = 24 * 3600;
    v[11].cooldownSeconds = 12 * 3600;
    v[12].cooldownSeconds = 12 * 3600;
    v[13].cooldownSeconds = 12 * 3600;
    v[14].cooldownSeconds = 24 * 3600;
    return v;
}

struct StoryNoteDef {
    const char* title;
    const char* text;
};

const StoryNoteDef kStoryNotes[STORY_NOTE_COUNT] = {
    {"Окно сканера", "Шум складывается в окно на несколько минут. Сканер не лжёт — он просто не говорит, что видит."},
    {"Шрапнель пояса", "Залп приходит по разметке сонара. Один ход — чтобы уйти с отмеченной области 2×2."},
    {"Мелодия Стражей", "Немой и Поющий отвечают дугами тонов. Повтори — и реликт услышит."},
    {"Последний полёт", "Курс, борт, голос. Последние сорок часов «Каллисто» оборвались на «пробуждении света»."},
    {"Лунное течение", "Толчок каждые четыре хода; направление меняется по часовой стрелке. Якорные клетки держат."},
    {"Великий отлив", "Сорок ходов до возврата воды. Сухие залы дают воздух и лучшую добычу."},
    {"Песня в глубинах", "Четыре слоя сигнала: шум, голоса, имена, зов. Чем глубже слушаешь — тем громче он в голове."},
    {"Карантинный протокол", "Созвучие 4+ — и станция начинает слышать Хор в вентиляции."},
    {"Заседание штаба", "Капитан Торрес ведёт совет. Каждое решение — цена сейчас и следствие потом."},
    {"Кольца Нерея", "Три дуги, две пробы и растущий риск шторма. Жадность — главный враг."},
    {"Карта рукава", "Иней, Вулканар, Молчание. Слепой прыжок открыл три направления."},
    {"Тишина во льду", "Шум будит спящее. Шкала «Треск» решает, что проснётся."},
    {"Пепельная кузня", "Арсенал всё ещё штампует детали. Вопрос — для кого."},
    {"Ни одного сигнала", "Колония научилась не шуметь. Свет будит её — и охрану."},
    {"Пробуждение света", "Ретранслятор Люциды всё ещё ждёт, кто ответит."},
    {"Дети Крика", "Кит и Червь — оба порождения Крика. Совет выслушал обоих."},
};

}  // namespace

const std::vector<StoryEventDef>& storyEventDefs() {
    static const std::vector<StoryEventDef> base = makeStoryEventDefs();
    static std::vector<StoryEventDef> cache;
    static unsigned cacheRevision = 0;
    return localized(base, cache, cacheRevision, [](StoryEventDef& d) {
        d.name = tr(d.name);
        d.subtitle = tr(d.subtitle);
        d.world = tr(d.world);
        d.desc = tr(d.desc);
        d.rules = tr(d.rules);
        d.reward = tr(d.reward);
    });
}

const char* storyModuleName(int id) {
    static const char* names[STORY_MODULE_COUNT] = {
        "ОСКОЛОЧНАЯ ПЛИТА", "ТИХИЙ БУР", "ЛУННЫЙ РЕЗЕЦ", "СТЕКЛЯННЫЙ КОЛПАК", "АВАРИЙНЫЙ МАЯК «КАЛЛИСТО»",
    };
    if (id < 0 || id >= STORY_MODULE_COUNT) return "?";
    return trc(names[id]);
}

std::string storyModuleDesc(int id) {
    static const char* descs[STORY_MODULE_COUNT] = {
        "Щит 25 в начале следующего событийного погружения.",
        "Одно разрушение стены или льда без шума.",
        "Открывает один приливный свод без траты Прилива.",
        "Блокирует один «шёпот» или приступ страха.",
        "Подсвечивает воздушные карманы и ближайший выход в начале событийного погружения.",
    };
    if (id < 0 || id >= STORY_MODULE_COUNT) return {};
    return tr(descs[id]);
}

const char* storyRelicName(int id) {
    static const char* names[STORY_RELIC_COUNT] = {
        "ПОЮЩИЙ КРИСТАЛЛ", "ТИХИЙ ЛУЧ", "ВЕНЕЦ ЛЮЦИДЫ", "МАЯК РУКАВА", "ПЕПЕЛЬНЫЙ ГРЕБЕНЬ",
    };
    if (id < 0 || id >= STORY_RELIC_COUNT) return "?";
    return trc(names[id]);
}

std::string storyRelicDesc(int id) {
    static const char* descs[STORY_RELIC_COUNT] = {
        "Реликвия слоя «Зов». Хранится в витрине «Экспедиции».",
        "Тишина, переданная в Хор. Финальная ветка «Тишина».",
        "Новый голос Хору. Финальная ветка «Ответ».",
        "Открытая Бездна. Финальная ветка «Дверь».",
        "Запретный рецепт Пепельной кузни.",
    };
    if (id < 0 || id >= STORY_RELIC_COUNT) return {};
    return tr(descs[id]);
}

std::string storyNoteTitle(int index) {
    if (index < 0 || index >= STORY_NOTE_COUNT) return {};
    return tr(kStoryNotes[index].title);
}

std::string storyNoteText(int index) {
    if (index < 0 || index >= STORY_NOTE_COUNT) return {};
    return tr(kStoryNotes[index].text);
}

// ---------------------------------------------------------------------------
// Persistent state helpers
// ---------------------------------------------------------------------------

bool storyHas(const StoryState& s, StoryFlag flag) {
    const int bit = static_cast<int>(flag);
    if (bit < 0 || bit >= STORY_FLAG_BITS) return false;
    return (s.flags & (1ULL << bit)) != 0;
}

void storySet(StoryState& s, StoryFlag flag, bool value) {
    const int bit = static_cast<int>(flag);
    if (bit < 0 || bit >= STORY_FLAG_BITS) return;
    if (value) s.flags |= (1ULL << bit);
    else s.flags &= ~(1ULL << bit);
}

int storyJournalCount(const StoryState& s) {
    int n = 0;
    for (int i = 0; i < 3; ++i)
        if (s.journalMask & (1 << i)) ++n;
    return n;
}

int storyRelicCount(const StoryState& s) {
    int n = 0;
    for (int i = 0; i < STORY_RELIC_COUNT; ++i) n += s.relics[static_cast<size_t>(i)] ? 1 : 0;
    return n;
}

int storyNoteCount(const StoryState& s) {
    int n = 0;
    for (int i = 0; i < STORY_NOTE_COUNT; ++i)
        if (s.notesMask & (1u << i)) ++n;
    return n;
}

int storyModuleCount(const StoryState& s, int moduleId) {
    if (moduleId < 0 || moduleId >= STORY_MODULE_COUNT) return 0;
    return s.modules[static_cast<size_t>(moduleId)];
}

void storyNormalize(StoryState& s) {
    s.signal = clampInt(s.signal, 0, 5);
    s.consonance = clampInt(s.consonance, 0, 5);
    s.tide = clampInt(s.tide, 0, 3);
    s.keys = clampInt(s.keys, 0, 2);
    s.journalMask &= 7;
    s.ceramics = std::max(0, s.ceramics);
    s.ice = std::max(0, s.ice);
    s.hearts = std::max(0, s.hearts);
    s.antidotes = std::max(0, s.antidotes);
    for (int& m : s.modules) m = clampInt(m, 0, 3);
    for (int& r : s.relics) r = r ? 1 : 0;
    s.notesMask &= (1u << STORY_NOTE_COUNT) - 1u;
    for (int& c : s.completions) c = std::max(0, c);
    s.guardianMask &= 3;
    for (int& m : s.guardianMethod) m = clampInt(m, 0, 3);
    s.callistoFlights &= 7;
    s.councilRuns = std::max(0, s.councilRuns);
    s.endingsMask &= 7;
    s.colonyChoice = clampInt(s.colonyChoice, 0, 3);
    s.gardenChoice = clampInt(s.gardenChoice, 0, 2);
    s.forgeCrafted = std::max(0, s.forgeCrafted);
    if (s.carrierRaisedAt < 0) s.carrierRaisedAt = 0;
    if (storyHas(s, StoryFlag::CarrierReady)) storySet(s, StoryFlag::CarrierFound, true);
}

std::string storySerialize(const StoryState& s) {
    std::string out = "v1";
    auto add = [&](const char* key, long long value) {
        out.push_back(';');
        out += key;
        out.push_back('=');
        out += std::to_string(value);
    };
    add("signal", s.signal);
    add("cons", s.consonance);
    add("tide", s.tide);
    add("keys", s.keys);
    add("journal", s.journalMask);
    add("cer", s.ceramics);
    add("ice", s.ice);
    add("heart", s.hearts);
    add("anti", s.antidotes);
    add("mod", 0);  // replaced below
    out.resize(out.size() - 2);
    out += "=" + joinNumbers(s.modules.data(), STORY_MODULE_COUNT);
    add("rel", 0);
    out.resize(out.size() - 2);
    out += "=" + joinNumbers(s.relics.data(), STORY_RELIC_COUNT);
    add("notes", static_cast<long long>(s.notesMask));
    add("flags", 0);
    out.resize(out.size() - 2);
    out += "=" + std::to_string(s.flags);
    add("gm", s.guardianMask);
    add("gmet", 0);
    out.resize(out.size() - 2);
    out += "=" + joinNumbers(s.guardianMethod.data(), 2);
    add("comp", 0);
    out.resize(out.size() - 2);
    out += "=" + joinNumbers(s.completions.data(), STORY_EVENT_COUNT);
    add("last", 0);
    out.resize(out.size() - 2);
    out.push_back('=');
    for (int i = 0; i < STORY_EVENT_COUNT; ++i) {
        if (i > 0) out.push_back(',');
        out += std::to_string(s.lastEnded[static_cast<size_t>(i)]);
    }
    add("flights", s.callistoFlights);
    add("council", s.councilRuns);
    add("endings", s.endingsMask);
    add("colony", s.colonyChoice);
    add("garden", s.gardenChoice);
    add("forge", s.forgeCrafted);
    add("raise", s.carrierRaisedAt);
    return out;
}

bool storyDeserialize(const std::string& text, StoryState& out) {
    if (text.empty()) return false;
    StoryState s;
    bool sawAnything = false;
    for (const std::string& part : splitText(text, ';')) {
        if (part.empty()) continue;
        if (part == "v1") {
            sawAnything = true;
            continue;
        }
        const size_t eq = part.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = part.substr(0, eq);
        const std::string val = part.substr(eq + 1);
        sawAnything = true;
        if (key == "signal") s.signal = static_cast<int>(toNumber(val));
        else if (key == "cons") s.consonance = static_cast<int>(toNumber(val));
        else if (key == "tide") s.tide = static_cast<int>(toNumber(val));
        else if (key == "keys") s.keys = static_cast<int>(toNumber(val));
        else if (key == "journal") s.journalMask = static_cast<int>(toNumber(val));
        else if (key == "cer") s.ceramics = static_cast<int>(toNumber(val));
        else if (key == "ice") s.ice = static_cast<int>(toNumber(val));
        else if (key == "heart") s.hearts = static_cast<int>(toNumber(val));
        else if (key == "anti") s.antidotes = static_cast<int>(toNumber(val));
        else if (key == "mod") {
            auto v = parseNumberList(val);
            for (int i = 0; i < STORY_MODULE_COUNT && i < static_cast<int>(v.size()); ++i)
                s.modules[static_cast<size_t>(i)] = v[static_cast<size_t>(i)];
        } else if (key == "rel") {
            auto v = parseNumberList(val);
            for (int i = 0; i < STORY_RELIC_COUNT && i < static_cast<int>(v.size()); ++i)
                s.relics[static_cast<size_t>(i)] = v[static_cast<size_t>(i)];
        } else if (key == "notes") s.notesMask = static_cast<unsigned int>(toUNumber(val));
        else if (key == "flags") s.flags = toUNumber(val);
        else if (key == "gm") s.guardianMask = static_cast<int>(toNumber(val));
        else if (key == "gmet") {
            auto v = parseNumberList(val);
            for (int i = 0; i < 2 && i < static_cast<int>(v.size()); ++i)
                s.guardianMethod[static_cast<size_t>(i)] = v[static_cast<size_t>(i)];
        } else if (key == "comp") {
            auto v = parseNumberList(val);
            for (int i = 0; i < STORY_EVENT_COUNT && i < static_cast<int>(v.size()); ++i)
                s.completions[static_cast<size_t>(i)] = v[static_cast<size_t>(i)];
        } else if (key == "last") {
            auto v = parseLongList(val);
            for (int i = 0; i < STORY_EVENT_COUNT && i < static_cast<int>(v.size()); ++i)
                s.lastEnded[static_cast<size_t>(i)] = v[static_cast<size_t>(i)];
        } else if (key == "flights") s.callistoFlights = static_cast<int>(toNumber(val));
        else if (key == "council") s.councilRuns = static_cast<int>(toNumber(val));
        else if (key == "endings") s.endingsMask = static_cast<int>(toNumber(val));
        else if (key == "colony") s.colonyChoice = static_cast<int>(toNumber(val));
        else if (key == "garden") s.gardenChoice = static_cast<int>(toNumber(val));
        else if (key == "forge") s.forgeCrafted = static_cast<int>(toNumber(val));
        else if (key == "raise") s.carrierRaisedAt = static_cast<int>(toNumber(val));
    }
    if (!sawAnything) return false;
    storyNormalize(s);
    out = s;
    return true;
}

// ---------------------------------------------------------------------------
// Availability
// ---------------------------------------------------------------------------

bool storyEventUnlocked(const StoryState& s, const Profile& profile, int eventIndex) {
    if (eventIndex < 0 || eventIndex >= STORY_EVENT_COUNT) return false;
    const int endings = endingsUnlockedCount(profile);
    const int lore = loreUnlockedCount(profile);
    switch (eventIndex) {
        case 0: return lore >= 1;
        case 1: return s.signal >= 1;
        case 2:
            if (endings < 1 || s.signal < 2) return false;
            if ((s.guardianMask & 3) == 3) return false;
            if ((s.guardianMask & 1) == 0) return true;
            return s.keys >= 1 && s.journalMask != 0;
        case 3: return s.keys >= 1 && s.signal >= 3 && s.journalMask != 7;
        case 4: return endings >= 1;
        case 5: return endings >= 1;
        case 6: return lore >= 1;
        case 7: return s.consonance >= 4;
        case 8: return endings >= 1;
        case 9: return endings >= 1;
        case 10:
            return s.keys >= 1 && storyJournalCount(s) >= 1 && s.signal >= 4 &&
                   storyHas(s, StoryFlag::CarrierReady);
        case 11:
        case 12:
        case 13: return storyHas(s, StoryFlag::MapKnown);
        case 14:
            return s.signal >= 5 && s.keys >= 2 && storyJournalCount(s) >= 3 && storyHas(s, StoryFlag::MapKnown);
        default: break;
    }
    return false;
}

std::string storyEventLockReason(const StoryState& s, const Profile& profile, int eventIndex) {
    if (storyEventUnlocked(s, profile, eventIndex)) return {};
    const int endings = endingsUnlockedCount(profile);
    const int lore = loreUnlockedCount(profile);
    switch (eventIndex) {
        case 0: return tr("НУЖНА ХОТЯ БЫ ОДНА ОТКРЫТАЯ ХРОНИКА");
        case 1: return tr("НУЖЕН СИГНАЛ 1+");
        case 2: {
            if (endings < 1) return tr("НУЖНА ХОТЯ БЫ ОДНА КОНЦОВКА");
            if (s.signal < 2) return tr("НУЖЕН СИГНАЛ 2+");
            if ((s.guardianMask & 3) == 3) return tr("ОБА СТРАЖА УЖЕ ОТВЕТИЛИ");
            return tr("ВТОРОЙ СТРАЖ ЖДЁТ НАЧАЛА ИСТОРИИ «КАЛЛИСТО»");
        }
        case 3: {
            if (s.keys < 1) return tr("НУЖЕН КЛЮЧ СТРАЖА");
            if (s.signal < 3) return tr("НУЖЕН СИГНАЛ 3+");
            return tr("ЖУРНАЛ «КАЛЛИСТО» УЖЕ СОБРАН");
        }
        case 4:
        case 5:
        case 8:
        case 9: return tr("НУЖНА ХОТЯ БЫ ОДНА КОНЦОВКА");
        case 6: return tr("НУЖНА ОТКРЫТАЯ ХРОНИКА");
        case 7: return tr("ТРЕВОГА ТОЛЬКО ПРИ СОЗВУЧИИ 4+");
        case 10: {
            if (s.keys < 1) return tr("НУЖЕН КЛЮЧ СТРАЖА");
            if (storyJournalCount(s) < 1) return tr("НУЖНА ХОТЯ БЫ ОДНА ЧАСТЬ ЖУРНАЛА «КАЛЛИСТО»");
            if (s.signal < 4) return tr("НУЖЕН СИГНАЛ 4+");
            if (!storyHas(s, StoryFlag::CarrierReady))
                return tr("НУЖЕН ГОТОВЫЙ КОВЧЕГ «И'ХАРАН» — ОТКРОЙТЕ ВЕРФЬ [F]");
            return tr("НЕДОСТУПНО");
        }
        case 11:
        case 12:
        case 13: return tr("НУЖНА КАРТА РУКАВА — СОВЕРШИТЕ СЛЕПОЙ ПРЫЖОК");
        case 14: {
            if (s.signal < 5) return tr("НУЖЕН СИГНАЛ 5");
            if (s.keys < 2) return tr("НУЖНЫ ОБА КЛЮЧА СТРАЖЕЙ");
            if (storyJournalCount(s) < 3) return tr("НУЖЕН ВЕСЬ ЖУРНАЛ «КАЛЛИСТО» — 3 ЧАСТИ");
            if (!storyHas(s, StoryFlag::MapKnown)) return tr("НУЖНА КАРТА РУКАВА");
            return tr("НЕДОСТУПНО");
        }
        default: break;
    }
    return tr("НЕДОСТУПНО");
}

int storyTravelFee(int eventIndex) {
    switch (eventIndex) {
        case 11: return STORY_TRAVEL_FEE;
        case 12: return STORY_TRAVEL_FEE;
        case 13: return STORY_TRAVEL_FEE;
        case 14: return STORY_TRAVEL_FEE * 2;
        default: return 0;
    }
}

int storyCooldownLeft(const StoryState& s, int eventIndex, std::time_t now) {
    if (eventIndex < 0 || eventIndex >= STORY_EVENT_COUNT) return 0;
    const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(eventIndex)];
    if (d.daily || d.cooldownSeconds <= 0) return 0;
    const long long last = s.lastEnded[static_cast<size_t>(eventIndex)];
    if (last <= 0) return 0;
    const long long ready = last + d.cooldownSeconds;
    if (static_cast<long long>(now) >= ready) return 0;
    return clampInt(static_cast<int>(ready - static_cast<long long>(now)), 0, d.cooldownSeconds);
}

bool storyDailyWindowOpen(int eventIndex, std::time_t now) {
    if (eventIndex < 0 || eventIndex >= STORY_EVENT_COUNT) return false;
    const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(eventIndex)];
    if (!d.daily) return true;
    const int sec = localSecondsOfDayAt(now);
    const int start = ((d.startSecondsOfDay % SECONDS_PER_DAY) + SECONDS_PER_DAY) % SECONDS_PER_DAY;
    return (sec - start + SECONDS_PER_DAY) % SECONDS_PER_DAY < d.durationSeconds;
}

int storyDailySecondsLeft(int eventIndex, std::time_t now) {
    if (eventIndex < 0 || eventIndex >= STORY_EVENT_COUNT) return 0;
    const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(eventIndex)];
    if (!d.daily || !storyDailyWindowOpen(eventIndex, now)) return 0;
    const int sec = localSecondsOfDayAt(now);
    const int start = ((d.startSecondsOfDay % SECONDS_PER_DAY) + SECONDS_PER_DAY) % SECONDS_PER_DAY;
    return std::max(0, d.durationSeconds - (sec - start + SECONDS_PER_DAY) % SECONDS_PER_DAY);
}

namespace {

std::string clockFromSeconds(long long seconds) {
    const long long sec = std::max<long long>(0, seconds);
    if (sec >= 86400) return fmt("%lld ДН.", (sec + 86399) / 86400);
    return fmt("%02lld:%02lld:%02lld", sec / 3600, (sec / 60) % 60, sec % 60);
}

// Orbital exits consume one Nerey ice; the daily ocean dives do not.
int storyIceCost(int eventIndex) {
    switch (eventIndex) {
        case 1:
        case 2:
        case 3:
        case 9: return 1;
        default: return 0;
    }
}

}  // namespace

std::string storyEventStatusText(const StoryState& s, const Profile& profile, int eventIndex, std::time_t now,
                                 Color& color) {
    if (!storyEventUnlocked(s, profile, eventIndex)) {
        color = pal::TextMuted;
        return tr("ЗАКРЫТО");
    }
    const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(eventIndex)];
    if (d.daily && !storyDailyWindowOpen(eventIndex, now)) {
        color = pal::TextDim;
        return fmt("ОКНО %s–%s", clockText(d.startSecondsOfDay).c_str(),
                   clockText(d.startSecondsOfDay + d.durationSeconds).c_str());
    }
    const int cd = storyCooldownLeft(s, eventIndex, now);
    if (cd > 0) {
        color = pal::Amber;
        return fmt("ПЕРЕЗАРЯДКА %s", clockFromSeconds(cd).c_str());
    }
    const int iceCost = storyIceCost(eventIndex);
    if (iceCost > 0 && s.ice < iceCost) {
        color = pal::Amber;
        return fmt("НУЖЕН ЛЁД НЕРЕЯ: %d", iceCost);
    }
    const int fee = storyTravelFee(eventIndex);
    if (fee > 0 && profile.bank < fee) {
        color = pal::Amber;
        return fmt("НУЖНО %d ТРИТИЯ НА РЕЙС", fee);
    }
    if (eventIndex == 7 && s.consonance >= 4) {
        color = pal::Magenta;
        return tr("ТРЕВОГА АКТИВНА");
    }
    color = pal::Green;
    return tr("ГОТОВО");
}

int storyEventIceCost(int eventIndex) { return storyIceCost(eventIndex); }

bool storyEventReady(const StoryState& s, const Profile& profile, int eventIndex, std::time_t now,
                     std::string* reason) {
    auto fail = [&](const std::string& why) {
        if (reason) *reason = why;
        return false;
    };
    if (eventIndex < 0 || eventIndex >= STORY_EVENT_COUNT) return fail(tr("НЕДОСТУПНО"));
    if (!storyEventUnlocked(s, profile, eventIndex)) return fail(storyEventLockReason(s, profile, eventIndex));
    const StoryEventDef& d = storyEventDefs()[static_cast<size_t>(eventIndex)];
    if (d.daily && !storyDailyWindowOpen(eventIndex, now)) {
        return fail(fmt("ОКНО %s–%s ПО МЕСТНОМУ ВРЕМЕНИ", clockText(d.startSecondsOfDay).c_str(),
                        clockText(d.startSecondsOfDay + d.durationSeconds).c_str()));
    }
    const int cd = storyCooldownLeft(s, eventIndex, now);
    if (cd > 0) return fail(fmt("ПЕРЕЗАРЯДКА %s", clockFromSeconds(cd).c_str()));
    const int iceCost = storyIceCost(eventIndex);
    if (iceCost > 0 && s.ice < iceCost) {
        return fail(fmt("НУЖЕН ЛЁД НЕРЕЯ: %d ШТ. (НА СКЛАДЕ %d)", iceCost, s.ice));
    }
    const int fee = storyTravelFee(eventIndex);
    if (fee > 0 && profile.bank < fee) {
        return fail(fmt("НУЖНО %d ТРИТИЯ НА РЕЙС (НА СКЛАДЕ %d)", fee, profile.bank));
    }
    if (reason) reason->clear();
    return true;
}

int storyDiveEventFor(int eventIndex) {
    switch (eventIndex) {
        case 1:
        case 2:
        case 3:
        case 4:
        case 5:
        case 7:
        case 11:
        case 13: return eventIndex;
        default: return -1;
    }
}

int storyDiveBiome(int eventIndex) {
    switch (eventIndex) {
        case 0: return 3;   // сканер: руины
        case 1: return 3;   // пояс: обломки
        case 2: return 7;   // стражи: последний ковчег
        case 3: return 7;
        case 4: return 4;   // приливный пояс
        case 5: return 4;   // великий отлив
        case 6: return 5;   // песня: коралловый риф
        case 7: return 2;   // карантин: ковчег-семя (станция)
        case 8: return 0;
        case 9: return 4;
        case 10: return 3;
        case 11: return 3;  // Иней: кристальный ковчег
        case 12: return 1;  // Вулканар: вулканические оазисы
        case 13: return 6;  // Молчание: сердце аномалии
        case 14: return 6;
        default: return 0;
    }
}

int storyDiveSector(int eventIndex) {
    switch (eventIndex) {
        case 1: return 4;
        case 2: return 8;
        case 3: return 8;
        case 4: return 5;
        case 5: return 5;
        case 7: return 3;
        case 11: return 4;
        case 13: return 7;
        default: return 3;
    }
}

std::string storyDiveGoalText(int eventIndex) {
    switch (eventIndex) {
        case 1: return tr("Соберите минимум три керамические жилы и дойдите до шлюза.");
        case 2: return tr("Одолейте двух варденов и вынесите ключ из глыбы Стража.");
        case 3: return tr("Выполните задачу вылета и вернитесь к разлому.");
        case 4: return tr("Активируйте лунные желоба в их фазы и дойдите до разлома.");
        case 5: return tr("Вынесите добычу до возврата прилива и дойдите до разлома.");
        case 7: return tr("Погасите три поющих узла и дойдите до разлома.");
        case 11: return tr("Найдите три замёрзших голоса и дойдите до разлома.");
        case 13: return tr("Включите узел питания, найдите выход и решите судьбу колонии.");
        default: return tr("Дойдите до разлома.");
    }
}

// ---------------------------------------------------------------------------
// Council «Каллисто-II» agenda
// ---------------------------------------------------------------------------

int storyCouncilOptionCount(int item) {
    switch (item) {
        case 0: return 3;
        case 1: return 4;
        case 2: return 2;
        case 3: return 2;
        case 4: return 3;
        case 5: return 3;
        case 6: return 1;
        case 7: return 3;
        default: return 0;
    }
}

std::string storyCouncilTitle(int item) {
    static const char* titles[8] = {
        "ОРАНЖЕРЕЯ И ВОЗДУХ",
        "СУДЬБА ЖУРНАЛА «КАЛЛИСТО»",
        "ХОЛОД В ВЕНТИЛЯЦИИ",
        "КЕРАМИЧЕСКАЯ ЗАПЛАТА",
        "ОБРАЗЕЦ КИТА",
        "ОБРАЗЕЦ ЧЕРВЯ",
        "ДЕТИ КРИКА",
        "БЕЖЕНЕЦ",
    };
    if (item < 0 || item >= 8) return {};
    return tr(titles[item]);
}

std::string storyCouncilBody(int item) {
    static const char* bodies[8] = {
        "Капитан Торрес просит закрыть контур оранжереи: станции нужен воздух.",
        "Каждая часть журнала — рычаг. Кому доверить данные экспедиции?",
        "Созвучие 2+: вентиляция начинает петь. Совет требует решения.",
        "Три керамики закроют прореху в своде станции.",
        "Некротический кит из Великого отлива ждёт решения Совета.",
        "Образец Абиссального Червя можно изучить, продать или переплавить.",
        "Кит и Червь — оба порождения Крика. Совет слушает обоих.",
        "Из колонии «Молчание» вышел беженец. Что с ним делать?",
    };
    if (item < 0 || item >= 8) return {};
    return tr(bodies[item]);
}

std::string storyCouncilOptionLabel(int item, int opt) {
    static const char* labels[8][4] = {
        {"15 ТРИТИЯ", "2 КЕРАМИКИ", "ОТКАЗ", ""},
        {"СТАНЦИИ", "КОМПАНИИ", "СТРАЖАМ", "СЕБЕ"},
        {"1 ЛЁД", "ОТЛОЖИТЬ", "", ""},
        {"РЕМОНТ", "ПРОДАТЬ КОМПАНИИ", "", ""},
        {"ЛАБОРАТОРИИ", "КОМПАНИИ", "КУЗНЕ", ""},
        {"ЛАБОРАТОРИИ", "КОМПАНИИ", "КУЗНЕ", ""},
        {"ВЫСЛУШАТЬ ОБОИХ", "", "", ""},
        {"ПРИЮТИТЬ", "ВЫДАТЬ КОМПАНИИ", "КАРАНТИН", ""},
    };
    if (item < 0 || item >= 8 || opt < 0 || opt >= 4) return {};
    if (!labels[item][opt][0]) return {};
    return tr(labels[item][opt]);
}

std::string storyCouncilOptionDesc(int item, int opt) {
    static const char* descs[8][4] = {
        {"Целостность станции +5%.", "Целостность станции +5%.", "Целостность станции −3%.", ""},
        {"Целостность станции +3%, флаг финала.", "+20 трития на склад.", "+1 Созвучие.", "Флаг финала."},
        {"Созвучие −1.", "Целостность станции −4%.", "", ""},
        {"Целостность станции +8%.", "+18 трития на склад.", "", ""},
        {"Полевая запись и флаг финала.", "+25 трития на склад.", "+2 Керамики.", ""},
        {"Полевая запись и флаг финала.", "+20 трития на склад.", "+1 Лёд Нерея.", ""},
        {"Полевая запись «Дети Крика» и флаг финала.", "", "", ""},
        {"Флаг финала, целостность станции −2%.", "+15 трития на склад.", "Флаг финала.", ""},
    };
    if (item < 0 || item >= 8 || opt < 0 || opt >= 4) return {};
    if (!descs[item][opt][0]) return {};
    return tr(descs[item][opt]);
}

void storyBuildCouncilAgenda(const StoryState& s, const Profile& profile, std::vector<int>& out) {
    (void)profile;
    out.clear();
    auto has = [&](std::initializer_list<StoryFlag> flags) {
        for (StoryFlag f : flags)
            if (storyHas(s, f)) return true;
        return false;
    };
    out.push_back(0);
    auto tryAdd = [&](int id, bool cond) {
        if (!cond || static_cast<int>(out.size()) >= 3) return;
        for (int existing : out)
            if (existing == id) return;
        out.push_back(id);
    };
    const bool journalDecided =
        has({StoryFlag::JournalStation, StoryFlag::JournalCompany, StoryFlag::JournalGuardians, StoryFlag::JournalSelf});
    const bool whaleDecided =
        has({StoryFlag::CouncilWhaleLab, StoryFlag::CouncilWhaleCompany, StoryFlag::CouncilWhaleForge});
    const bool wormDecided =
        has({StoryFlag::CouncilWormLab, StoryFlag::CouncilWormCompany, StoryFlag::CouncilWormForge});
    const bool childrenDecided = storyHas(s, StoryFlag::ChildrenOfCry);
    const bool refugeeDecided = has({StoryFlag::CouncilRefugeeSheltered, StoryFlag::CouncilRefugeeCompany,
                                     StoryFlag::CouncilRefugeeQuarantined});
    const bool colonyVisited = s.colonyChoice != 0 || storyHas(s, StoryFlag::ColonyWoken) ||
                               storyHas(s, StoryFlag::ColonyReactor) || storyHas(s, StoryFlag::ColonySilence);

    tryAdd(1, s.journalMask != 0 && !journalDecided);
    tryAdd(6, storyHas(s, StoryFlag::WhaleSample) && storyHas(s, StoryFlag::WormSample) && !childrenDecided);
    tryAdd(4, storyHas(s, StoryFlag::WhaleSample) && !whaleDecided);
    tryAdd(5, storyHas(s, StoryFlag::WormSample) && !wormDecided);
    tryAdd(7, colonyVisited && !refugeeDecided);
    tryAdd(2, s.consonance >= 2);
    tryAdd(3, true);
    tryAdd(2, true);
}

}  // namespace triton
