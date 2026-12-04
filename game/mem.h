#pragma once

#include <windows.h>

#include <cstdint>
#include <cstring>

// Guarded access to the game's memory.
namespace faps::mem {

inline bool copy(void* target, std::uintptr_t source, std::size_t bytes) noexcept {
    if (source < 0x10000) return false;
    __try {
        std::memcpy(target, reinterpret_cast<const void*>(source), bytes);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline bool write(std::uintptr_t target, const void* source, std::size_t bytes) noexcept {
    if (target < 0x10000) return false;
    __try {
        std::memcpy(reinterpret_cast<void*>(target), source, bytes);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template<class T> bool read(std::uintptr_t at, T& value) noexcept { return copy(&value, at, sizeof(T)); }

inline std::uintptr_t pointer(std::uintptr_t at) noexcept {
    std::uintptr_t value = 0;
    return read(at, value) ? value : 0;
}

}
