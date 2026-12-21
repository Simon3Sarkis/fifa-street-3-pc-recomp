// fifastreet3 - PC SETTINGS in the game's five languages.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace fs3 {

// `english` in a console language (XLanguage: 3 German, 4 French, 5 Spanish, 6 Italian), as it is
// if there is no translation (numbers, names) or for any other language.
std::string Translate(std::string_view english, uint32_t language);

}  // namespace fs3
