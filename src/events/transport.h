#pragma once

#include "events.h"

namespace triton {

// The transport convoy: daily 20:00–20:30 window that opens the contract
// board and swaps the menu background while it is live.
EventDef transportConvoy();

}  // namespace triton
