#pragma once

#include <string>

namespace holdem::gui {

enum class Presentation {
    Setup,
    Game
};

void requestPresentation(Presentation presentation, int preferredWidth, int preferredHeight);

// ISO-639 language code of the preferred system/UI language（"zh" 或 "en"）。
std::string systemLanguageCode();

} // namespace holdem::gui
