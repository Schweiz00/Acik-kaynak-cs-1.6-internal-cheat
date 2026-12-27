#include "memory.h"
#include "logger.h"
#include <psapi.h>
#include <vector>
#pragma comment(lib, "psapi.lib")

namespace core::mem {

uintptr_t module_base(const char* name) {
    return reinterpret_cast<uintptr_t>(GetModuleHandleA(name));
}

bool module_range(const char* name, uintptr_t& base, size_t& size) {
    HMODULE h = GetModuleHandleA(name);
    if (!h) return false;
    MODULEINFO mi{};
    if (!GetModuleInformation(GetCurrentProcess(), h, &mi, sizeof(mi))) return false;
    base = reinterpret_cast<uintptr_t>(mi.lpBaseOfDll);
    size = mi.SizeOfImage;
    return true;
}

// "AA BB ?? CC" -> bytes + wildcard mask
static bool parse_pattern(const char* pattern, std::vector<uint8_t>& bytes, std::vector<bool>& wild) {
    const char* p = pattern;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        if (p[0] == '?') {
            bytes.push_back(0);
            wild.push_back(true);
            p++; if (*p == '?') p++;
        } else {
            uint8_t b = 0;
            for (int i = 0; i < 2 && *p && *p != ' '; i++, p++) {
                char c = *p; uint8_t n = 0;
                if (c >= '0' && c <= '9') n = c - '0';
                else if (c >= 'a' && c <= 'f') n = 10 + c - 'a';
                else if (c >= 'A' && c <= 'F') n = 10 + c - 'A';
                else return false;
                b = (b << 4) | n;
            }
            bytes.push_back(b);
            wild.push_back(false);
        }
    }
    return !bytes.empty();
}

uintptr_t find_pattern(const char* module_name, const char* pattern) {
    uintptr_t base = 0; size_t size = 0;
    if (!module_range(module_name, base, size)) {
        log::err("find_pattern: module %s not loaded", module_name);
        return 0;
    }
    std::vector<uint8_t> bytes;
    std::vector<bool> wild;
    if (!parse_pattern(pattern, bytes, wild)) {
        log::err("find_pattern: bad pattern");
        return 0;
    }
    const size_t n = bytes.size();
    const uint8_t* mem = reinterpret_cast<uint8_t*>(base);
    for (size_t i = 0; i + n <= size; i++) {
        bool ok = true;
        for (size_t j = 0; j < n; j++) {
            if (!wild[j] && mem[i + j] != bytes[j]) { ok = false; break; }
        }
        if (ok) return base + i;
    }
    return 0;
}

}
