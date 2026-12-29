// toml++'s implementation, compiled once for the whole library, without exceptions (ADR 0002). The
// port's library is built with them, so we compile our own. lib/CMakeLists.txt gives this file the
// settings of every file that includes toml++, and TOML_IMPLEMENTATION besides.
#include <toml++/toml.hpp>
