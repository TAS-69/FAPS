// The swap chain slot beside a mod that attaches again whenever the slot is not its own, as Kliffhanger 0.5.0 does:
// in either order, every call must come out at the real function once.
#include <windows.h>
#include <dxgi1_6.h>
#include <array>
#include <cstdio>
#include <iterator>
#include <string>

using CSFH_t = HRESULT (STDMETHODCALLTYPE*)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*,
    IDXGIOutput*, IDXGISwapChain1**);
#define LOG(...) (void)0
#include "../overlay/hooks/dx12/creation_chain.h"
static CSFH_t oFactoryCreateSwapChainForHwnd = nullptr;
static void** g_factoryVt = nullptr;
static void* g_factoryFn = nullptr;
static thread_local void** creatingTable = nullptr;
static CSFH_t NextGameFactoryCreate(IDXGIFactory2* self);
static int studioCalls = 0, otherCalls = 0;

static HRESULT STDMETHODCALLTYPE hkFactoryCreateSwapChainForHwnd(IDXGIFactory2* self, IUnknown* device, HWND window, const DXGI_SWAP_CHAIN_DESC1* desc,
    const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* full, IDXGIOutput* output, IDXGISwapChain1** made) {
    if (++studioCalls > 50) ExitProcess(3);
    const auto next = NextGameFactoryCreate(self);
    if (!next) return DXGI_ERROR_INVALID_CALL;
    const auto outer = creatingTable;
    creatingTable = *reinterpret_cast<void***>(self);
    const auto result = next(self, device, window, desc, full, output, made);
    creatingTable = outer;
    return result;
}
#include "../overlay/hooks/dx12/game_factory.h"

// The other mod: takes the slot again whenever it does not hold it, and calls what it found there last.
static CSFH_t otherNext = nullptr;
static HRESULT STDMETHODCALLTYPE otherCreate(IDXGIFactory2* self, IUnknown* device, HWND window, const DXGI_SWAP_CHAIN_DESC1* desc,
    const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* full, IDXGIOutput* output, IDXGISwapChain1** made) {
    if (++otherCalls > 50) ExitProcess(4);
    return otherNext(self, device, window, desc, full, output, made);
}
static void otherObserve(IDXGIFactory2* factory) {
    auto** slot = *reinterpret_cast<void***>(factory) + 15;
    if (*slot == reinterpret_cast<void*>(&otherCreate)) return;
    otherNext = reinterpret_cast<CSFH_t>(*slot);
    DWORD old = 0;
    VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old);
    *slot = reinterpret_cast<void*>(&otherCreate);
    VirtualProtect(slot, sizeof(void*), old, &old);
}

static int failures = 0;
static void check(bool good, const char* what) {
    if (good) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}

int main() {
    IDXGIFactory2* factory = nullptr;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) return 2;
    auto** table = *reinterpret_cast<void***>(factory);
    auto* const real = table[15];
    check(hex::creation::PristineEntry(table + 15) == real, "the file names the real function");
    for (const bool otherFirst : {true, false}) {
        DWORD old = 0;
        VirtualProtect(table + 15, sizeof(void*), PAGE_READWRITE, &old);
        table[15] = real;
        gameFactoryCount = 0;
        oFactoryCreateSwapChainForHwnd = nullptr;
        for (int factories = 0; factories < 3; ++factories) {
            if (otherFirst) { otherObserve(factory); ObserveFactory(factory); }
            else { ObserveFactory(factory); otherObserve(factory); }
            check(hex::creation::PristineEntry(table + 15) == real, "a patched slot still names the real function");
            studioCalls = otherCalls = 0;
            IDXGISwapChain1* made = nullptr;
            DXGI_SWAP_CHAIN_DESC1 desc{};
            // No device: the real function answers with its own error, which is how it is known to have been reached.
            const auto wanted = reinterpret_cast<CSFH_t>(real)(factory, nullptr, GetDesktopWindow(), &desc, nullptr, nullptr, &made);
            const auto result = factory->CreateSwapChainForHwnd(nullptr, GetDesktopWindow(), &desc, nullptr, nullptr, &made);
            check(result == wanted, "a call comes out at the real function");
            check(studioCalls >= 1 && studioCalls <= 2 && otherCalls >= 1 && otherCalls <= 2, "each mod is called once or twice");
        }
    }
    check(hex::creation::PristineEntry(new void*[4]) == nullptr, "a table outside modules has no file");
    std::printf(failures ? "%d factory checks failed\n" : "Factory checks passed\n", failures);
    return failures ? 1 : 0;
}
