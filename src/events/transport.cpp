#include "events/transport.h"

namespace triton {

EventDef transportConvoy() {
    EventDef ev;
    ev.id = "transport";
    ev.name = "ТРАНСПОРТНЫЙ КОНВОЙ";
    ev.company = "ТК «ГЛУБИННЫЙ ФРАХТ»";
    ev.tagline = "ВРЕМЕННОЕ СОБЫТИЕ";
    ev.desc = "Грузовой конвой компании «Глубинный фрахт» вошёл в док. Компания принимает тритий в "
              "оплату фрахта и выдаёт контракты на глубинные операции.";
    ev.window = EventWindow::Daily;
    ev.startSecondsOfDay = 20 * 3600;
    ev.durationSeconds = 30 * 60;
    ev.screen = "contracts";
    ev.bg = "transport";
    return ev;
}

}  // namespace triton
