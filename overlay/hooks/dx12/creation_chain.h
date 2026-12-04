#pragma once

#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <vector>

namespace hex::creation {
enum class EntryState { Ours, Other, Unreadable, Cycle, HopLimit };
struct EntryObservation {
    EntryState state;
    void* destination;
};

using FactoryProbe = HRESULT (*)(void**);

inline HRESULT ProbeFactory(FactoryProbe probe, void** output, bool& faulted) {
    *output = nullptr;
    faulted = false;
    __try { return probe(output); }
    __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION
                  ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        *output = nullptr;
        faulted = true;
        return E_FAIL;
    }
}

inline bool Read(const void* source, void* destination, size_t size) {
    __try { std::memcpy(destination, source, size); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}


// What a slot of a module's own function table held before anything patched it, read from the module's file. Null when
// the table is not a module's or the file is not the one loaded.
inline void* PristineEntry(void** slot, HMODULE* owner = nullptr) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(slot), &module) || !module) return nullptr;
    if (owner) *owner = module;
    const auto base = reinterpret_cast<const unsigned char*>(module);
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 live{}, disk{};
    if (!Read(base, &dos, sizeof dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || !Read(base + dos.e_lfanew, &live, sizeof live)) return nullptr;
    const auto rva = static_cast<uint64_t>(reinterpret_cast<const unsigned char*>(slot) - base);
    wchar_t path[1024]{};
    const auto length = GetModuleFileNameW(module, path, 1024);
    if (!length || length >= 1024) return nullptr;
    const auto file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return nullptr;
    const auto readAt = [&](uint64_t at, void* target, DWORD size) {
        LARGE_INTEGER place;
        place.QuadPart = static_cast<LONGLONG>(at);
        DWORD got = 0;
        return SetFilePointerEx(file, place, nullptr, FILE_BEGIN) && ReadFile(file, target, size, &got, nullptr) && got == size;
    };
    void* found = nullptr;
    if (readAt(0, &dos, sizeof dos) && dos.e_magic == IMAGE_DOS_SIGNATURE && readAt(dos.e_lfanew, &disk, sizeof disk) &&
        disk.Signature == IMAGE_NT_SIGNATURE && disk.FileHeader.TimeDateStamp == live.FileHeader.TimeDateStamp &&
        disk.OptionalHeader.SizeOfImage == live.OptionalHeader.SizeOfImage && disk.FileHeader.NumberOfSections <= 96) {
        std::vector<IMAGE_SECTION_HEADER> sections(disk.FileHeader.NumberOfSections);
        const auto at = dos.e_lfanew + 24ull + disk.FileHeader.SizeOfOptionalHeader;
        if (!sections.empty() && readAt(at, sections.data(), static_cast<DWORD>(sections.size() * sizeof(IMAGE_SECTION_HEADER))))
            for (const auto& section : sections) {
                if (rva < section.VirtualAddress || rva + 8 > uint64_t(section.VirtualAddress) + section.SizeOfRawData) continue;
                uint64_t value = 0;
                const auto preferred = disk.OptionalHeader.ImageBase;
                if (readAt(section.PointerToRawData + (rva - section.VirtualAddress), &value, 8) && value > preferred &&
                    value < preferred + disk.OptionalHeader.SizeOfImage)
                    found = const_cast<unsigned char*>(base) + (value - preferred);
                break;
            }
    }
    CloseHandle(file);
    return found;
}

inline EntryObservation Observe(void* entry, void* ours) {
    void* visited[16]{};
    void* at = entry;
    for (unsigned hop = 0; hop < 16; ++hop) {
        if (at == ours && at) return {EntryState::Ours, at};
        for (unsigned i = 0; i < hop; ++i)
            if (visited[i] == at) return {EntryState::Cycle, at};
        visited[hop] = at;
        uint8_t code[16]{};
        if (!at || !Read(at, code, sizeof code)) return {EntryState::Unreadable, at};
        const uintptr_t address = reinterpret_cast<uintptr_t>(at);
        if (code[0] == 0xE9) {
            int32_t relative{}; std::memcpy(&relative, code + 1, sizeof relative);
            at = reinterpret_cast<void*>(address + 5 + static_cast<intptr_t>(relative));
        } else if (code[0] == 0xEB) {
            at = reinterpret_cast<void*>(address + 2 + static_cast<intptr_t>(static_cast<int8_t>(code[1])));
        } else if (code[0] == 0xFF && code[1] == 0x25) {
            int32_t relative{}; std::memcpy(&relative, code + 2, sizeof relative);
            if (!Read(reinterpret_cast<void*>(address + 6 + static_cast<intptr_t>(relative)), &at, sizeof at))
                return {EntryState::Unreadable, at};
        } else if (code[0] == 0x48 && code[1] == 0xB8 && code[10] == 0xFF && code[11] == 0xE0) {
            std::memcpy(&at, code + 2, sizeof at);
        } else {
            return {EntryState::Other, at};
        }
    }
    return at == ours && at ? EntryObservation{EntryState::Ours, at}
                           : EntryObservation{EntryState::HopLimit, at};
}
}
