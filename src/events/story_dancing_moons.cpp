#include "events/story_dancing_moons.h"

namespace triton {

StoryEventDef storyDancingMoonsDef() {
    StoryEventDef d;
    d.id = "dancing_moons";
    d.name = "ТАНЦУЮЩИЕ ЛУНЫ";
    d.subtitle = "ЛУННОЕ ТЕЧЕНИЕ";
    d.world = "ТРИТОН · ПРИЛИВНЫЕ ЗАЛЫ";
    d.desc = "Две луны Нерея в резонансе гонят по океану «призрачные приливы» — волны, которые чувствуешь давлением и "
        "течением. В этот час волну можно поймать и заставить работать.";
    d.rules = "Короткий спуск с модификатором ЛУННОЕ ТЕЧЕНИЕ: каждые 4 хода всё в зале сдвигает на клетку. Направление "
        "меняется по часовой стрелке и показано на HUD. Лунные желоба открыты только в свою фазу — активируйте их и "
        "дойдите до разлома.";
    d.reward = "1–2 заряда Прилива: один за рейд, второй — за все три жёлоба. Прилив тратится в «Великом отливе» и финале.";
    d.art = "05_dancing_moons";
    d.accent = rgba(79, 227, 242);
    d.backdrop = rgba(4, 18, 26);
    d.accent2 = rgba(201, 216, 232);
    d.daily = true;
    d.startSecondsOfDay = 18 * 3600;
    d.durationSeconds = 40 * 60;
    return d;
}

}  // namespace triton
