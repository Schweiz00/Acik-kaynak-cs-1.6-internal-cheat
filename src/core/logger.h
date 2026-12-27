#pragma once
#include <cstdio>

namespace core::log {
    void init();      // AllocConsole + stdout redirect
    void shutdown();

    void info(const char* fmt, ...);
    void warn(const char* fmt, ...);
    void err (const char* fmt, ...);
}
