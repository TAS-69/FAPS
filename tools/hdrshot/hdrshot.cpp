// hdrshot <out.png> [x y w h]           the primary monitor as composed
// hdrshot --game <out.png> [x y w h]    the game's window alone (Windows.Graphics.Capture): nothing drawn over it by
//                                       other windows - overlays, notifications - is in the picture
// hdrshot --video <seconds> <fps> <out width> <out height>
//                                       the game's window alone, as --game, `fps` frames a second, each mapped as a
//                                       screenshot is and scaled to the output size, written to stdout as raw 24-bit BGR
//                                       frames: | ffmpeg -f rawvideo -pixel_format bgr24 ...
// A screenshot of the primary monitor that looks right from an HDR desktop: the screen is read as it is composed, in
// linear scRGB half floats (1.0 = 80 nits), scaled so Windows' SDR white level is paper white, highlights above it rolled
// off smoothly rather than clipped, colours outside sRGB clamped, then sRGB-encoded and saved as an 8-bit PNG. On an SDR
// desktop the same path gives the plain image.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <wincodec.h>
#include <tlhelp32.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <fcntl.h>
#include <io.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <thread>
#include <cstdio>
#include <string>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowsapp.lib")

template<class T> struct Ptr {
    T* p = nullptr;
    ~Ptr() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() const { return p; }
    operator T*() const { return p; }
};

static float half(uint16_t h) {
    const uint32_t sign = (h >> 15) & 1, exponent = (h >> 10) & 0x1f, mantissa = h & 0x3ff;
    float v;
    if (exponent == 0) v = std::ldexp(static_cast<float>(mantissa), -24);
    else if (exponent == 31) v = mantissa ? 0.f : 65504.f;
    else v = std::ldexp(static_cast<float>(mantissa | 0x400), static_cast<int>(exponent) - 25);
    return sign ? -v : v;
}

// Windows' SDR white level for the monitor showing `device` (\\.\DISPLAY1), in nits; 80 when it cannot be read.
static float sdrWhite(const wchar_t* device) {
    UINT32 paths = 0, modes = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &paths, &modes) != ERROR_SUCCESS) return 80.f;
    std::vector<DISPLAYCONFIG_PATH_INFO> p(paths);
    std::vector<DISPLAYCONFIG_MODE_INFO> m(modes);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &paths, p.data(), &modes, m.data(), nullptr) != ERROR_SUCCESS) return 80.f;
    for (UINT32 i = 0; i < paths; ++i) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof source;
        source.header.adapterId = p[i].sourceInfo.adapterId;
        source.header.id = p[i].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || wcscmp(source.viewGdiDeviceName, device) != 0) continue;
        DISPLAYCONFIG_SDR_WHITE_LEVEL white{};
        white.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL;
        white.header.size = sizeof white;
        white.header.adapterId = p[i].targetInfo.adapterId;
        white.header.id = p[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&white.header) == ERROR_SUCCESS && white.SDRWhiteLevel) return white.SDRWhiteLevel / 1000.f * 80.f;
    }
    return 80.f;
}

static float srgb(float linear) {
    linear = std::clamp(linear, 0.f, 1.f);
    return linear <= .0031308f ? linear * 12.92f : 1.055f * std::pow(linear, 1.f / 2.4f) - .055f;
}

// The biggest visible top-level window of CrimsonDesert.exe.
static HWND gameWindow() {
    DWORD pid = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W e{sizeof e};
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
        if (_wcsicmp(e.szExeFile, L"CrimsonDesert.exe") == 0) pid = e.th32ProcessID;
    CloseHandle(snap);
    if (!pid) return nullptr;
    struct Find { DWORD pid; HWND best; LONG area; } f{pid, nullptr, 0};
    EnumWindows([](HWND h, LPARAM p) -> BOOL {
        auto& f = *reinterpret_cast<Find*>(p);
        DWORD owner = 0;
        GetWindowThreadProcessId(h, &owner);
        RECT r{};
        if (owner != f.pid || !IsWindowVisible(h) || !GetClientRect(h, &r)) return TRUE;
        const LONG area = (r.right - r.left) * (r.bottom - r.top);
        if (area > f.area) { f.area = area; f.best = h; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&f));
    return f.best;
}

// Video: frames of the game's window, mapped as screenshots are, to stdout. A frame is sent every 1/fps seconds, the
// latest the window showed by then (the last again when nothing changed).
static int video(HWND window, ID3D11Device* device, ID3D11DeviceContext* context, const DXGI_OUTPUT_DESC& desc, double seconds,
                 double fps, int ow, int oh) {
    namespace wgc = winrt::Windows::Graphics::Capture;
    namespace wdx = winrt::Windows::Graphics::DirectX;
    if (!(seconds > 0) || !(fps > 0) || ow < 16 || oh < 16) return 2;
    auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    wgc::GraphicsCaptureItem item{nullptr};
    if (FAILED(interop->CreateForWindow(window, winrt::guid_of<wgc::GraphicsCaptureItem>(), winrt::put_abi(item)))) return 15;
    Ptr<IDXGIDevice> dxgi;
    device->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgi));
    winrt::com_ptr<IInspectable> inspectable;
    if (FAILED(CreateDirect3D11DeviceFromDXGIDevice(dxgi, inspectable.put()))) return 15;
    const auto d3d = inspectable.as<wdx::Direct3D11::IDirect3DDevice>();
    auto pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(d3d, wdx::DirectXPixelFormat::R16G16B16A16Float, 2, item.Size());
    auto session = pool.CreateCaptureSession(item);
    session.IsCursorCaptureEnabled(false);
    try { session.IsBorderRequired(false); } catch (...) {}
    session.StartCapture();
    const float scale = 80.f / sdrWhite(desc.DeviceName);
    std::vector<float> halves(65536);
    for (int i = 0; i < 65536; ++i) halves[static_cast<std::size_t>(i)] = half(static_cast<uint16_t>(i));
    std::array<BYTE, 4097> encode{};
    for (int i = 0; i <= 4096; ++i) encode[static_cast<std::size_t>(i)] = static_cast<BYTE>(std::lround(srgb(i / 4096.f) * 255.f));
    Ptr<ID3D11Texture2D> staging;
    int width = 0, height = 0;
    bool fresh = false;
    std::vector<BYTE> picture(static_cast<std::size_t>(ow) * oh * 3, 0);
    _setmode(_fileno(stdout), _O_BINARY);
    LARGE_INTEGER frequency{}, start{}, now{};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    const auto clock = [&] {
        QueryPerformanceCounter(&now);
        return static_cast<double>(now.QuadPart - start.QuadPart) / static_cast<double>(frequency.QuadPart);
    };
    const unsigned threads = std::clamp(std::thread::hardware_concurrency(), 1u, 16u);
    const int total = static_cast<int>(seconds * fps + .5);
    int result = 0;
    for (int index = 0; index < total && !result; ++index) {
        const double due = index / fps;
        // Every frame that arrives until this one is due; the latest is kept.
        for (;;) {
            while (auto frame = pool.TryGetNextFrame()) {
                auto access = frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
                Ptr<ID3D11Texture2D> texture;
                access->GetInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture));
                if (!staging.p) {
                    D3D11_TEXTURE2D_DESC td{};
                    texture->GetDesc(&td);
                    width = static_cast<int>((std::min)(td.Width, static_cast<UINT>(frame.ContentSize().Width)));
                    height = static_cast<int>((std::min)(td.Height, static_cast<UINT>(frame.ContentSize().Height)));
                    td.Usage = D3D11_USAGE_STAGING;
                    td.BindFlags = 0;
                    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                    td.MiscFlags = 0;
                    if (FAILED(device->CreateTexture2D(&td, nullptr, &staging))) {
                        result = 9;
                        break;
                    }
                }
                D3D11_TEXTURE2D_DESC arrived{};
                texture->GetDesc(&arrived);
                D3D11_TEXTURE2D_DESC kept{};
                staging->GetDesc(&kept);
                if (arrived.Width == kept.Width && arrived.Height == kept.Height) {
                    context->CopyResource(staging, texture);
                    fresh = true;
                }
                frame.Close();
            }
            const double at = clock();
            if (result || (at >= due && (staging.p || at > due + 3.))) break;
            Sleep(static_cast<DWORD>(std::clamp((due - at) * 1000., 1., 5.)));
        }
        if (result) break;
        if (fresh && staging.p) {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
                result = 10;
                break;
            }
            const auto* base = static_cast<const BYTE*>(mapped.pData);
            const auto rows = [&](int from, int to) {
                constexpr float knee = .8f;
                for (int oy = from; oy < to; ++oy) {
                    const float sy = (oy + .5f) * height / oh - .5f;
                    const int ya = std::clamp(static_cast<int>(std::floor(sy)), 0, height - 1), yb = std::min(ya + 1, height - 1);
                    const auto* a = reinterpret_cast<const uint16_t*>(base + static_cast<std::size_t>(ya) * mapped.RowPitch);
                    const auto* b = reinterpret_cast<const uint16_t*>(base + static_cast<std::size_t>(yb) * mapped.RowPitch);
                    BYTE* out = &picture[static_cast<std::size_t>(oy) * ow * 3];
                    for (int ox = 0; ox < ow; ++ox) {
                        const float sx = (ox + .5f) * width / ow - .5f;
                        const int xa = std::clamp(static_cast<int>(std::floor(sx)), 0, width - 1), xb = std::min(xa + 1, width - 1);
                        float c[3];
                        for (int k = 0; k < 3; ++k)
                            c[k] = std::max(0.f, (halves[a[xa * 4 + k]] + halves[a[xb * 4 + k]] + halves[b[xa * 4 + k]] + halves[b[xb * 4 + k]]) *
                                                     .25f * scale);
                        const float m = std::max({c[0], c[1], c[2]});
                        if (m > knee) {
                            const float rolled = knee + (1.f - knee) * (1.f - std::exp(-(m - knee) / (1.f - knee)));
                            for (auto& v : c) v *= rolled / m;
                        }
                        const auto code = [&](float v) { return encode[static_cast<std::size_t>(std::clamp(static_cast<int>(v * 4096.f + .5f), 0, 4096))]; };
                        out[ox * 3 + 0] = code(c[2]);
                        out[ox * 3 + 1] = code(c[1]);
                        out[ox * 3 + 2] = code(c[0]);
                    }
                }
            };
            std::vector<std::thread> workers;
            for (unsigned t = 0; t < threads; ++t)
                workers.emplace_back(rows, static_cast<int>(oh * t / threads), static_cast<int>(oh * (t + 1) / threads));
            for (auto& w : workers) w.join();
            context->Unmap(staging, 0);
            fresh = false;
        }
        if (std::fwrite(picture.data(), 1, picture.size(), stdout) != picture.size()) result = 12;  // the reader went away
    }
    std::fflush(stdout);
    session.Close();
    pool.Close();
    return result;
}

// One frame of a window, in scRGB half floats; false when it cannot be had.
static bool captureWindow(HWND window, ID3D11Device* device, ID3D11DeviceContext* context, std::vector<uint16_t>& pixels, UINT& width, UINT& height) {
    namespace wgc = winrt::Windows::Graphics::Capture;
    namespace wdx = winrt::Windows::Graphics::DirectX;
    auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    wgc::GraphicsCaptureItem item{nullptr};
    if (FAILED(interop->CreateForWindow(window, winrt::guid_of<wgc::GraphicsCaptureItem>(), winrt::put_abi(item)))) return false;
    Ptr<IDXGIDevice> dxgi;
    device->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgi));
    winrt::com_ptr<IInspectable> inspectable;
    if (FAILED(CreateDirect3D11DeviceFromDXGIDevice(dxgi, inspectable.put()))) return false;
    const auto d3d = inspectable.as<wdx::Direct3D11::IDirect3DDevice>();
    auto pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(d3d, wdx::DirectXPixelFormat::R16G16B16A16Float, 2, item.Size());
    auto session = pool.CreateCaptureSession(item);
    session.IsCursorCaptureEnabled(false);
    try { session.IsBorderRequired(false); } catch (...) {}
    session.StartCapture();
    wgc::Direct3D11CaptureFrame frame{nullptr};
    // The first frame or two can be from before the capture settled; take the third that arrives.
    int seen = 0;
    for (int waited = 0; waited < 3000 && seen < 3; waited += 5) {
        if (auto next = pool.TryGetNextFrame()) {
            frame = next;
            ++seen;
        } else Sleep(5);
    }
    if (!frame) { session.Close(); pool.Close(); return false; }
    auto access = frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
    Ptr<ID3D11Texture2D> texture;
    access->GetInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture));
    D3D11_TEXTURE2D_DESC td{};
    texture->GetDesc(&td);
    // The surface can be bigger than the window's content: take the content's size.
    width = (std::min)(td.Width, static_cast<UINT>(frame.ContentSize().Width));
    height = (std::min)(td.Height, static_cast<UINT>(frame.ContentSize().Height));
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    td.MiscFlags = 0;
    Ptr<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &staging))) return false;
    context->CopyResource(staging, texture);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) return false;
    pixels.resize(static_cast<std::size_t>(width) * height * 4);
    for (UINT y = 0; y < height; ++y)
        std::memcpy(&pixels[static_cast<std::size_t>(y) * width * 4], static_cast<const char*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch, width * 8);
    context->Unmap(staging, 0);
    frame.Close();
    session.Close();
    pool.Close();
    return true;
}

int wmain(int argc, wchar_t** argv) {
    const bool videoMode = argc >= 6 && wcscmp(argv[1], L"--video") == 0;
    const bool game = argc >= 2 && wcscmp(argv[1], L"--game") == 0;
    if (game) {
        ++argv;
        --argc;
    }
    if (argc < 2) {
        std::fwprintf(stderr, L"hdrshot [--game] <out.png> [x y w h]\n");
        return 2;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    Ptr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) return 3;
    // The primary monitor's output.
    Ptr<IDXGIAdapter1> adapter;
    Ptr<IDXGIOutput> output;
    DXGI_OUTPUT_DESC desc{};
    for (UINT a = 0; !output.p && factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
        for (UINT o = 0;; ++o) {
            Ptr<IDXGIOutput> candidate;
            if (adapter->EnumOutputs(o, &candidate) == DXGI_ERROR_NOT_FOUND) break;
            candidate->GetDesc(&desc);
            if (desc.DesktopCoordinates.left == 0 && desc.DesktopCoordinates.top == 0) {
                output.p = candidate.p;
                candidate.p = nullptr;
                break;
            }
        }
        if (!output.p) {
            adapter.p->Release();
            adapter.p = nullptr;
        }
    }
    if (!output.p) return 4;
    Ptr<ID3D11Device> device;
    Ptr<ID3D11DeviceContext> context;
    if (FAILED(D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) return 5;
    if (videoMode) {
        const HWND window = gameWindow();
        if (!window) {
            std::fwprintf(stderr, L"the game is not running\n");
            return 14;
        }
        return video(window, device, context, desc, _wtof(argv[2]), _wtof(argv[3]), _wtoi(argv[4]), _wtoi(argv[5]));
    }
    std::vector<uint16_t> pixels;
    UINT width = 0, height = 0;
    bool hdrDesktop = false;
    if (game) {
        const HWND window = gameWindow();
        if (!window) {
            std::fwprintf(stderr, L"the game is not running\n");
            return 14;
        }
        if (!captureWindow(window, device, context, pixels, width, height)) return 15;
        Ptr<IDXGIOutput6> output6;
        DXGI_OUTPUT_DESC1 d1{};
        if (SUCCEEDED(output->QueryInterface(__uuidof(IDXGIOutput6), reinterpret_cast<void**>(&output6))) && SUCCEEDED(output6->GetDesc1(&d1)))
            hdrDesktop = d1.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    } else {
    Ptr<IDXGIOutput5> output5;
    if (FAILED(output->QueryInterface(__uuidof(IDXGIOutput5), reinterpret_cast<void**>(&output5)))) return 6;
    const DXGI_FORMAT formats[]{DXGI_FORMAT_R16G16B16A16_FLOAT};
    Ptr<IDXGIOutputDuplication> duplication;
    if (FAILED(output5->DuplicateOutput1(device, 0, 1, formats, &duplication))) return 7;
    DXGI_OUTDUPL_DESC dd{};
    duplication->GetDesc(&dd);
    hdrDesktop = dd.ModeDesc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
    // A frame with something on it (the first can be empty).
    Ptr<ID3D11Texture2D> staging;
    for (int attempt = 0; attempt < 20 && pixels.empty(); ++attempt) {
        DXGI_OUTDUPL_FRAME_INFO info{};
        Ptr<IDXGIResource> resource;
        const HRESULT got = duplication->AcquireNextFrame(500, &info, &resource);
        if (got == DXGI_ERROR_WAIT_TIMEOUT) continue;
        if (FAILED(got)) return 8;
        if (info.LastPresentTime.QuadPart == 0 && attempt < 10) {
            duplication->ReleaseFrame();
            continue;
        }
        Ptr<ID3D11Texture2D> frame;
        resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&frame));
        D3D11_TEXTURE2D_DESC td{};
        frame->GetDesc(&td);
        width = td.Width;
        height = td.Height;
        td.Usage = D3D11_USAGE_STAGING;
        td.BindFlags = 0;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        td.MiscFlags = 0;
        if (FAILED(device->CreateTexture2D(&td, nullptr, &staging))) return 9;
        context->CopyResource(staging, frame);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) return 10;
        pixels.resize(static_cast<std::size_t>(width) * height * 4);
        for (UINT y = 0; y < height; ++y)
            std::memcpy(&pixels[static_cast<std::size_t>(y) * width * 4], static_cast<const char*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch, width * 8);
        context->Unmap(staging, 0);
        duplication->ReleaseFrame();
    }
    }
    if (pixels.empty()) return 11;
    // The crop, in the monitor's pixels.
    int x0 = 0, y0 = 0, w = static_cast<int>(width), h = static_cast<int>(height);
    if (argc >= 6) {
        x0 = std::clamp(_wtoi(argv[2]), 0, static_cast<int>(width) - 1);
        y0 = std::clamp(_wtoi(argv[3]), 0, static_cast<int>(height) - 1);
        w = std::clamp(_wtoi(argv[4]), 1, static_cast<int>(width) - x0);
        h = std::clamp(_wtoi(argv[5]), 1, static_cast<int>(height) - y0);
    }
    const float white = sdrWhite(desc.DeviceName);
    const float scale = 80.f / white;       // scRGB to paper white = 1
    constexpr float knee = .8f;             // highlights above this roll off toward 1
    std::vector<BYTE> rgb(static_cast<std::size_t>(w) * h * 3);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const auto* p = &pixels[(static_cast<std::size_t>(y + y0) * width + static_cast<std::size_t>(x + x0)) * 4];
            float c[3]{(std::max)(0.f, half(p[0]) * scale), (std::max)(0.f, half(p[1]) * scale), (std::max)(0.f, half(p[2]) * scale)};
            const float m = (std::max)({c[0], c[1], c[2]});
            if (m > knee) {
                const float rolled = knee + (1.f - knee) * (1.f - std::exp(-(m - knee) / (1.f - knee)));
                for (auto& v : c) v *= rolled / m;
            }
            auto* out = &rgb[(static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x)) * 3];
            // WIC's 24bpp BGR.
            out[0] = static_cast<BYTE>(std::lround(srgb(c[2]) * 255.f));
            out[1] = static_cast<BYTE>(std::lround(srgb(c[1]) * 255.f));
            out[2] = static_cast<BYTE>(std::lround(srgb(c[0]) * 255.f));
        }
    Ptr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return 12;
    Ptr<IWICStream> stream;
    wic->CreateStream(&stream);
    if (FAILED(stream->InitializeFromFilename(argv[1], GENERIC_WRITE))) return 13;
    Ptr<IWICBitmapEncoder> encoder;
    wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    encoder->Initialize(stream, WICBitmapEncoderNoCache);
    Ptr<IWICBitmapFrameEncode> frameOut;
    encoder->CreateNewFrame(&frameOut, nullptr);
    frameOut->Initialize(nullptr);
    frameOut->SetSize(static_cast<UINT>(w), static_cast<UINT>(h));
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    frameOut->SetPixelFormat(&format);
    frameOut->WritePixels(static_cast<UINT>(h), static_cast<UINT>(w) * 3, static_cast<UINT>(rgb.size()), rgb.data());
    frameOut->Commit();
    encoder->Commit();
    std::wprintf(L"%ls%ls %dx%d, SDR white %.0f nits%ls\n", argv[1], game ? L" (game window)" : L"", w, h, white, hdrDesktop ? L", HDR" : L"");
    return 0;
}
