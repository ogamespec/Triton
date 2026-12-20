#include "events/abyssal.h"

#include "data.h"

namespace triton {

EventDef abyssalEvent() {
    EventDef ev;
    ev.id = "abyssal";
    ev.name = "АБИССАЛЬ";
    ev.company = "ЗАКРЫТАЯ АКВАТОРИЯ";
    ev.tagline = "ПОСТОЯННАЯ АНОМАЛИЯ";
    ev.desc = "За границами карт «Каллисто-II» лежит мёртвая равнина: тысячи клеток открытого ила, "
              "пещеры в базальтовых массивах и разбитые ковчеги-семена И'Тарров. Ресурсы равнины не "
              "восстанавливаются, а по илу ходит то, что крупнее челнока. После каждого заплыва "
              "лебёдке станции нужен час на перенастройку.";
    ev.window = EventWindow::Cooldown;
    ev.cooldownSeconds = ABYSSAL_COOLDOWN_SECONDS;
    ev.screen = "abyssal";
    ev.bg = "";
    return ev;
}

}  // namespace triton
