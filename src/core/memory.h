#pragma once
#include <cstdint>
#include <windows.h>

namespace core::mem {

    // Returns module base, or 0 if not loaded.
    uintptr_t module_base(const char* name);

    // Returns [base, size) of a loaded module.
    bool module_range(const char* name, uintptr_t& base, size_t& size);

    // Pattern scan. Pattern: "AA BB ?? CC" (?? = wildcard byte).
    // Returns absolute address, or 0.
    uintptr_t find_pattern(const char* module_name, const char* pattern);

    // Resolve a relative call/jmp (E8 or E9) at `ip` to its absolute target.
    inline uintptr_t resolve_rel32(uintptr_t ip) {
        return ip + 5 + *reinterpret_cast<int32_t*>(ip + 1);
    }

    // Read a 32-bit absolute pointer following a MOV/LEA opcode at `ip + offset`.
    template <typename T>
    inline T read_at(uintptr_t addr) { return *reinterpret_cast<T*>(addr); }
}
