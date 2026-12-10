#pragma once

#include <spdlog/spdlog.h>

#include <cstdlib>

// Termina con codigo 1 si la condicion falla.
inline void Check(bool ok, const char* what)
{
    spdlog::info("{}: {}", ok ? "OK  " : "FAIL", what);

    if (!ok)
        std::exit(1);
}