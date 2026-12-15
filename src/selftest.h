#pragma once

#include <string>

namespace triton {

class App;

int runSelfTestMode(const std::string& reportPath);
void runScreenshotTour(App& app, const std::string& directory);

}  // namespace triton
