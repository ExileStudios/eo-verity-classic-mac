// Library members Retro68's PowerPC libstdc++ declares but does not contain.
//
// <string> declares std::string's members as instantiated in the library (extern template), so a unit that does not
// inline the move constructor calls the library's copy of it, which the PowerPC build of the library lacks
// (client/adapt's Fixes.cpp and Reconnect.cpp do). The 68000 library has it; instantiating it here as well makes a
// weak definition the linker keeps once.
#include <string>

template std::basic_string<char>::basic_string(std::basic_string<char>&&) noexcept;
