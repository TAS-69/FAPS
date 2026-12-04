#pragma once

// Only the game's DXGI imports and factory instances returned to it are instrumented.
using CreateFactory1 = HRESULT (WINAPI*)(REFIID, void**);
using CreateFactory2 = HRESULT (WINAPI*)(UINT, REFIID, void**);
static CreateFactory1 nextFactory1 = nullptr;
static CreateFactory2 nextFactory2 = nullptr;
static SRWLOCK factoryInstallLock = SRWLOCK_INIT;
struct GameFactoryRoute {
    void** table = nullptr;
    CSFH_t next = nullptr;
    CSFH_t ground = nullptr;  // the table's own function, below every mod
};
static std::array<GameFactoryRoute, 16> gameFactories;
static std::size_t gameFactoryCount = 0;


static CSFH_t NextGameFactoryCreate(IDXGIFactory2* self)
{
    auto* table = *reinterpret_cast<void***>(self);
    // A mod that attached on both sides of this one calls back in here, and this one's next is that mod again.
    const bool again = creatingTable == table;
    AcquireSRWLockShared(&factoryInstallLock);
    auto next = oFactoryCreateSwapChainForHwnd;
    for (auto i = gameFactoryCount; i != 0; --i) {
        if (gameFactories[i - 1].table != table) continue;
        next = again ? gameFactories[i - 1].ground : gameFactories[i - 1].next;
        break;
    }
    ReleaseSRWLockShared(&factoryInstallLock);
    static bool said = false;
    if (again && !said) {
        said = true;
        LOG("Another overlay called back into the factory slot. Going straight to the function below both.");
    }
    return next;
}

static void ObserveFactory(void* object)
{
    if (!object) return;
    auto* unknown = static_cast<IUnknown*>(object);
    IDXGIFactory2* factory = nullptr;
    if (FAILED(unknown->QueryInterface(IID_PPV_ARGS(&factory))) || !factory) return;
    void** table = nullptr;
    void* entry = nullptr;
    if (hex::creation::Read(factory, &table, sizeof(table)) && table)
        hex::creation::Read(table + 15, &entry, sizeof(entry));
    const auto replacement = reinterpret_cast<void*>(&hkFactoryCreateSwapChainForHwnd);
    if (entry && hex::creation::Observe(entry, replacement).state == hex::creation::EntryState::Other) {
        AcquireSRWLockExclusive(&factoryInstallLock);
        // Once per table. If something else has the slot now, it was put there on top of this one and calls it;
        // attaching again on top of that would make the two call each other without end.
        bool attached = false;
        for (std::size_t i = 0; i < gameFactoryCount; ++i) attached |= gameFactories[i].table == table;
        auto* slot = table + 15;
        HMODULE owner = nullptr, holder = nullptr;
        auto* ground = attached ? nullptr : hex::creation::PristineEntry(slot, &owner);
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(entry), &holder);
        // Without the function below, only an untouched table is safe to join.
        if (!attached && !ground && holder != owner) {
            attached = true;
            static bool said = false;
            if (!said) LOG("Another mod holds the factory slot and the function below it is not known, so it is left alone.");
            said = true;
        }
        if (!attached && gameFactoryCount < gameFactories.size()) {
            if (!ground) ground = entry;
            DWORD protection = 0;
            if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &protection)) {
                const auto seen = InterlockedCompareExchangePointer(slot, replacement, entry);
                DWORD ignored = 0;
                VirtualProtect(slot, sizeof(void*), protection, &ignored);
                if (seen == entry) {
                    gameFactories[gameFactoryCount++] = {table, reinterpret_cast<CSFH_t>(entry), reinterpret_cast<CSFH_t>(ground)};
                    if (!oFactoryCreateSwapChainForHwnd) oFactoryCreateSwapChainForHwnd = reinterpret_cast<CSFH_t>(entry);
                    g_factoryFn = entry;
                    g_factoryVt = table;
                    LOG("FAPS attached to the game factory slot.");
                }
            }
        }
        ReleaseSRWLockExclusive(&factoryInstallLock);
    }
    factory->Release();
}

static HRESULT WINAPI OnGameFactory1(REFIID iid, void** output)
{
    const auto result = nextFactory1(iid, output);
    if (SUCCEEDED(result) && output) ObserveFactory(*output);
    return result;
}

static HRESULT WINAPI OnGameFactory2(UINT flags, REFIID iid, void** output)
{
    const auto result = nextFactory2(flags, iid, output);
    if (SUCCEEDED(result) && output) ObserveFactory(*output);
    return result;
}

template<class Fn>
static bool SwapFactoryImport(IMAGE_THUNK_DATA64* slot, Fn hook, Fn& previous)
{
    auto** address = reinterpret_cast<void**>(&slot->u1.Function);
    DWORD old = 0;
    if (!VirtualProtect(address, sizeof(void*), PAGE_READWRITE, &old)) return false;
    const auto current = *address;
    previous = reinterpret_cast<Fn>(current);
    const bool swapped = current && InterlockedCompareExchangePointer(address,
        reinterpret_cast<void*>(hook), current) == current;
    DWORD ignored = 0;
    VirtualProtect(address, sizeof(void*), old, &ignored);
    return swapped;
}

static bool InstallGameFactoryImports()
{
    const auto base = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (!base || dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 || dos->e_lfanew > 4096)
        return false;
    const auto pe = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (pe->Signature != IMAGE_NT_SIGNATURE || pe->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
        return false;
    const auto index = pe->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!index.VirtualAddress || index.Size < sizeof(IMAGE_IMPORT_DESCRIPTOR)) return false;
    const auto begin = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + index.VirtualAddress);
    const auto limit = index.Size / sizeof(IMAGE_IMPORT_DESCRIPTOR);
    bool first = false, second = false;
    for (std::size_t i = 0; i < limit && begin[i].Name; ++i)
    {
        const auto& item = begin[i];
        if (_stricmp(reinterpret_cast<const char*>(base + item.Name), "dxgi.dll") != 0 ||
            !item.OriginalFirstThunk || !item.FirstThunk) continue;
        const auto lookup = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + item.OriginalFirstThunk);
        auto write = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + item.FirstThunk);
        for (std::size_t k = 0; lookup[k].u1.AddressOfData; ++k)
        {
            if (IMAGE_SNAP_BY_ORDINAL64(lookup[k].u1.Ordinal)) continue;
            const auto name = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + lookup[k].u1.AddressOfData);
            if (!first && std::strcmp(name->Name, "CreateDXGIFactory1") == 0)
                first = SwapFactoryImport(write + k, &OnGameFactory1, nextFactory1);
            if (!second && std::strcmp(name->Name, "CreateDXGIFactory2") == 0)
                second = SwapFactoryImport(write + k, &OnGameFactory2, nextFactory2);
        }
    }
    LOG("Factory import route: CreateDXGIFactory1=%d, CreateDXGIFactory2=%d.", first, second);
    return first || second;
}
