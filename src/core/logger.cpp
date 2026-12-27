#include "logger.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>

namespace core::log {

static FILE* g_out = nullptr;
static HANDLE g_console = nullptr;

void init() {
    if (g_out) return;
    AllocConsole();
    SetConsoleTitleA("cs16-internal");
    // Pencerede tıklanan yer seçiliyken yazma bekler ve günlük yazan oyun donar.
    const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode;
    if (GetConsoleMode(in, &mode))
        SetConsoleMode(in, (mode & ~ENABLE_QUICK_EDIT_MODE) | ENABLE_EXTENDED_FLAGS);
    freopen_s(&g_out, "CONOUT$", "w", stdout);
    freopen_s(&g_out, "CONOUT$", "w", stderr);
    g_console = GetStdHandle(STD_OUTPUT_HANDLE);
    info("logger up");
}

void shutdown() {
    if (!g_out) return;
    fclose(g_out);
    FreeConsole();
    g_out = nullptr;
}

static void write(WORD color, const char* tag, const char* fmt, va_list ap) {
    if (!g_out) return;
    SetConsoleTextAttribute(g_console, color);
    printf("[%s] ", tag);
    SetConsoleTextAttribute(g_console, 7);
    vprintf(fmt, ap);
    printf("\n");
    fflush(stdout);
}

void info(const char* fmt, ...) { va_list a; va_start(a, fmt); write(10, "info", fmt, a); va_end(a); }
void warn(const char* fmt, ...) { va_list a; va_start(a, fmt); write(14, "warn", fmt, a); va_end(a); }
void err (const char* fmt, ...) { va_list a; va_start(a, fmt); write(12, "err ", fmt, a); va_end(a); }

}
