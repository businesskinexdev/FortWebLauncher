#include "common.h"
#include "mini_json.h"
#include "modes.h"
#include "music_player.h"
#include "pak_reader.h"
#include "ui_strings.h"
#include "updater.h"
#include "version.h"

#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <windowsx.h>
#include <winhttp.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT_PTR TIMER_PING = 1;
constexpr UINT_PTR TIMER_PREWARM = 2;

enum class BootPhase {
    Radar = 0,
    RadarFadeOut,
    BgFadeIn,
    UiFadeIn,
    Ready
};

enum class DrawerMode {
    Settings = 0,
    Updates,
    Friends
};

enum class HitId {
    None = 0,
    BtnDownloads,
    BtnFriends,
    BtnSettings,
    BtnMin,
    BtnMax,
    BtnClose,
    ServerRow,
    BtnLaunch,
    BtnLaunchGear,
    BtnDiscord,
    BtnSyncMini,
    StatWins,
    StatKills,
    StatMatches,
    SettingsBackdrop,
    SettingsBack,
    DropLanguage,
    DropRegion,
    MusicSlider,
    ChkHide,
    LinkOpenDir,
    LinkOpenAppData,
    LinkSyncData,
    LinkCheckUpdate,
    BtnDrawerDownload,
    BtnDrawerCheckUpdate,
    FriendsTabList,
    FriendsTabAdd,
    FriendsTabSettings,
    DropdownItemBase = 1000
};

enum class OpenDropdown {
    None = 0,
    Language,
    Region
};

struct DecodedImage {
    UINT width = 0;
    UINT height = 0;
    std::vector<uint8_t> pixels;
    bool Valid() const { return width > 0 && height > 0 && pixels.size() == static_cast<size_t>(width) * height * 4; }
};

struct DecodedAssetBundle {
    DecodedImage bg;
    DecodedImage logo;
    DecodedImage discordBg;
    DecodedImage iconDl;
    DecodedImage iconFriends;
    DecodedImage iconSettings;
};

struct CareerData {
    bool valid = false;
    std::wstring who;
    std::string region = "eu";
    int64_t wins = 0;
    int64_t kills = 0;
    int64_t matches = 0;
    int64_t xp = 0;
    int64_t seconds = 0;
    std::wstring tipWins;
    std::wstring tipKills;
    std::wstring tipMatches;
};

struct LayoutRects {
    D2D1_RECT_F topbar{};
    D2D1_RECT_F btnDownloads{};
    D2D1_RECT_F btnFriends{};
    D2D1_RECT_F btnSettings{};
    D2D1_RECT_F btnMin{};
    D2D1_RECT_F btnMax{};
    D2D1_RECT_F btnClose{};

    D2D1_RECT_F leftPanel{};
    D2D1_RECT_F serverRow{};
    D2D1_RECT_F btnLaunch{};
    D2D1_RECT_F btnLaunchGear{};
    D2D1_RECT_F btnDiscord{};
    D2D1_RECT_F profileCard{};
    D2D1_RECT_F btnSyncMini{};
    D2D1_RECT_F statWins{};
    D2D1_RECT_F statKills{};
    D2D1_RECT_F statMatches{};
    D2D1_RECT_F statXp{};
    D2D1_RECT_F errorBanner{};

    D2D1_RECT_F drawer{};
    D2D1_RECT_F settingsBack{};
    D2D1_RECT_F dropLanguage{};
    D2D1_RECT_F dropRegion{};
    D2D1_RECT_F musicSliderHit{};
    D2D1_RECT_F musicSliderTrack{};
    D2D1_RECT_F chkHide{};
    D2D1_RECT_F linkOpenDir{};
    D2D1_RECT_F linkOpenAppData{};
    D2D1_RECT_F linkSyncData{};
    D2D1_RECT_F linkCheckUpdate{};
    D2D1_RECT_F notesBox{};
    D2D1_RECT_F btnDrawerDownload{};
    D2D1_RECT_F drawerProgressTrack{};
    D2D1_RECT_F btnDrawerCheckUpdate{};
    D2D1_RECT_F friendsTabs[3]{};
    D2D1_RECT_F dropdownMenu{};
    std::vector<D2D1_RECT_F> dropdownItems;

    // cached bio text heights (zero DirectWrite allocations per frame)
    float hDesc1 = 40.0f;
    float hDesc2 = 34.0f;
    float hDisc = 28.0f;
};

// window & core state
HWND g_hwnd = nullptr;
float g_dpi = 96.0f;
float g_widthDip = 1024.0f;
float g_heightDip = 620.0f;
bool g_trackingMouse = false;
bool g_launcherClosing = false;
bool g_hiddenForGame = false;
bool g_windowFocused = true;
bool g_windowMinimized = false;

std::wstring g_exeDir;
std::wstring g_dataDir;
std::wstring g_winUser;
PakArchive g_pak;
LauncherSettings g_settings;
CareerData g_career;
JsonVal g_storageRoot;
MusicPlayer g_music;

// async decoded images
std::mutex g_assetsMutex;
DecodedAssetBundle g_decodedAssets;
bool g_assetsDecoded = false;
bool g_bitmapsUploaded = false;

// boot choreography & high-fps animation clock
BootPhase g_bootPhase = BootPhase::Radar;
std::chrono::steady_clock::time_point g_bootStartTime;
std::chrono::steady_clock::time_point g_lastFrameTime;
float g_phaseElapsed = 0.0f;
float g_radarPulseT = 0.0f;
float g_radarAlpha = 1.0f;
float g_bgAlpha = 0.0f;
float g_uiAlpha = 0.0f;
bool g_musicFadeStarted = false;

// server status
std::atomic<bool> g_pingInFlight{false};
bool g_serverChecked = false;
bool g_serverOnline = false;
int g_serverPingMs = -1;

// client + prewarm + sync processes
std::atomic<bool> g_clientRunning{false};
std::atomic<bool> g_syncInFlight{false};
std::mutex g_syncMutex;
HANDLE g_syncProcess = nullptr;
std::mutex g_prewarmMutex;
HANDLE g_prewarmProcess = nullptr;
DWORD g_prewarmPid = 0;

// updater state
std::atomic<bool> g_updateChecking{false};
std::atomic<bool> g_updateDownloading{false};
std::mutex g_updateMutex;
UpdateCheckResult g_lastUpdate;
std::wstring g_downloadedUpdatePath;
std::string g_updateError;
std::string g_updateUiState;
std::wstring g_updateLatestVer;
std::wstring g_updateTitle;
std::wstring g_updateNotes;
int64_t g_updateAssetSize = 0;
std::wstring g_updateSettingsMsg;
int g_updateProgress = 0;

// interactive UI state
bool g_settingsOpen = false;
DrawerMode g_drawerMode = DrawerMode::Settings;
float g_drawerProgress = 0.0f;
float g_notesScrollY = 0.0f;
float g_notesMaxScroll = 0.0f;
int g_friendsTab = 0;
OpenDropdown g_openDropdown = OpenDropdown::None;
HitId g_hoverId = HitId::None;
int g_hoverDropdownIdx = -1;
bool g_mouseDown = false;
bool g_draggingMusicSlider = false;
D2D1_POINT_2F g_mouseDip{-1000.0f, -1000.0f};
std::wstring g_prefsStatusMsg;
std::wstring g_errorBannerMsg;
LayoutRects g_layout;
bool g_layoutDirty = true;
std::string g_cachedBioLang;
float g_cachedBioWidth = -1.0f;
float g_cachedHDesc1 = 40.0f;
float g_cachedHDesc2 = 34.0f;
float g_cachedHDisc = 28.0f;

// Direct2D / DirectWrite resources
ComPtr<ID2D1Factory> g_d2dFactory;
ComPtr<IDWriteFactory> g_dwriteFactory;
ComPtr<ID2D1HwndRenderTarget> g_rt;
ComPtr<ID2D1SolidColorBrush> g_brush;
ComPtr<ID2D1Layer> g_fadeLayer;
ComPtr<ID2D1GeometryGroup> g_discordGeo;
ComPtr<ID2D1PathGeometry> g_radarPylonGeo;

ComPtr<IDWriteTextFormat> g_fmtTitle;
ComPtr<IDWriteTextFormat> g_fmtBody;
ComPtr<IDWriteTextFormat> g_fmtSmall;
ComPtr<IDWriteTextFormat> g_fmtSmallBold;
ComPtr<IDWriteTextFormat> g_fmtTinyBold;
ComPtr<IDWriteTextFormat> g_fmtLaunch;
ComPtr<IDWriteTextFormat> g_fmtBtn;
ComPtr<IDWriteTextFormat> g_fmtStatVal;
ComPtr<IDWriteTextFormat> g_fmtStatLbl;
ComPtr<IDWriteTextFormat> g_fmtAccount;
ComPtr<IDWriteTextFormat> g_fmtSettingsHead;
ComPtr<IDWriteTextFormat> g_fmtSelect;
ComPtr<IDWriteTextFormat> g_fmtLink;
ComPtr<IDWriteTextFormat> g_fmtFooter;
ComPtr<IDWriteTextFormat> g_fmtRadarText;

ComPtr<ID2D1Bitmap> g_bmpBg;
ComPtr<ID2D1Bitmap> g_bmpLogo;
ComPtr<ID2D1Bitmap> g_bmpDiscordBg;
ComPtr<ID2D1Bitmap> g_bmpIconDl;
ComPtr<ID2D1Bitmap> g_bmpIconFriends;
ComPtr<ID2D1Bitmap> g_bmpIconSettings;

// helpers
inline D2D1_COLOR_F HexColor(uint32_t rgb, float a = 1.0f) {
    return D2D1::ColorF(
        ((rgb >> 16) & 0xFF) / 255.0f,
        ((rgb >> 8) & 0xFF) / 255.0f,
        (rgb & 0xFF) / 255.0f,
        a);
}

inline bool PtInRectF(const D2D1_RECT_F& r, float x, float y) {
    return r.right > r.left && r.bottom > r.top && x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

inline float EaseOutCubic(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

inline float EaseOutQuad(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    float inv = 1.0f - t;
    return 1.0f - inv * inv;
}

bool ShouldMusicPlay() {
    return g_musicFadeStarted && !g_launcherClosing && !g_clientRunning.load() && g_windowFocused && !g_windowMinimized;
}

void UpdateMusicTarget(float fadeMs = 350.0f) {
    g_music.SetAudible(ShouldMusicPlay(), fadeMs);
}

bool IsAnimating() {
    if (g_launcherClosing || g_windowMinimized) return false;
    if (g_bootPhase != BootPhase::Ready) return true;
    float targetDrawer = g_settingsOpen ? 1.0f : 0.0f;
    if (std::fabs(targetDrawer - g_drawerProgress) > 0.001f) return true;
    return false;
}

void RequestRepaint(bool dirtyLayout = false) {
    if (dirtyLayout) g_layoutDirty = true;
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

float QueryWindowDpi(HWND hwnd) {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        using Fn = UINT(WINAPI*)(HWND);
        auto fn = reinterpret_cast<Fn>(GetProcAddress(user32, "GetDpiForWindow"));
        if (fn) {
            UINT d = fn(hwnd);
            if (d >= 72) return static_cast<float>(d);
        }
    }
    return 96.0f;
}

std::wstring FormatNumberCommas(int64_t n) {
    std::wstring s = std::to_wstring(n);
    int insertPos = static_cast<int>(s.size()) - 3;
    while (insertPos > 0) {
        s.insert(static_cast<size_t>(insertPos), 1, L',');
        insertPos -= 3;
    }
    return s;
}

std::wstring FormatPlaytime(int64_t seconds) {
    if (seconds <= 0) return L"";
    int64_t mins = seconds / 60;
    int64_t hrs = mins / 60;
    int64_t rem = mins % 60;
    if (hrs > 0) return std::to_wstring(hrs) + L"h " + std::to_wstring(rem) + L"m";
    return std::to_wstring(mins) + L"m";
}

std::wstring FormatFileSize(int64_t bytes) {
    if (bytes <= 0) return L"";
    wchar_t buf[32]{};
    if (bytes >= 1024 * 1024) {
        swprintf(buf, 32, L"%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024) {
        swprintf(buf, 32, L"%.0f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        swprintf(buf, 32, L"%lld B", static_cast<long long>(bytes));
    }
    return std::wstring(buf);
}

// ---------------------------------------------------------------------------
// Off-thread WIC asset decoding
// ---------------------------------------------------------------------------
// decodes and area-averages (WIC Fant) in premultiplied PBGRA so downscaled PNGs never alias or fringe
DecodedImage DecodePakImageOnWorker(
    IWICImagingFactory* wic,
    const std::vector<std::string>& names,
    UINT maxW = 0,
    UINT maxH = 0) {
    DecodedImage img;
    if (!wic) return img;

    for (const auto& name : names) {
        std::vector<uint8_t> bytes;
        std::string mime;
        if (!g_pak.Read("assets.local/" + name, bytes, mime) || bytes.empty()) continue;

        ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size())));
        if (!stream) continue;

        ComPtr<IWICBitmapDecoder> decoder;
        if (FAILED(wic->CreateDecoderFromStream(
                stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder))) {
            continue;
        }
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(0, &frame))) continue;

        ComPtr<IWICFormatConverter> conv;
        if (FAILED(wic->CreateFormatConverter(&conv))) continue;
        if (FAILED(conv->Initialize(
                frame.Get(), GUID_WICPixelFormat32bppPBGRA,
                WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeMedianCut))) {
            continue;
        }

        UINT srcW = 0, srcH = 0;
        if (FAILED(conv->GetSize(&srcW, &srcH)) || srcW == 0 || srcH == 0) continue;

        ComPtr<IWICBitmapSource> source = conv;
        UINT outW = srcW;
        UINT outH = srcH;

        if ((maxW > 0 && srcW > maxW) || (maxH > 0 && srcH > maxH)) {
            double sx = (maxW > 0) ? (static_cast<double>(maxW) / srcW) : 1.0;
            double sy = (maxH > 0) ? (static_cast<double>(maxH) / srcH) : 1.0;
            double scale = (std::min)(sx, sy);
            if (scale < 1.0) {
                outW = (std::max)(1u, static_cast<UINT>(std::lround(srcW * scale)));
                outH = (std::max)(1u, static_cast<UINT>(std::lround(srcH * scale)));

                ComPtr<IWICBitmapScaler> scaler;
                if (SUCCEEDED(wic->CreateBitmapScaler(&scaler)) &&
                    SUCCEEDED(scaler->Initialize(conv.Get(), outW, outH, WICBitmapInterpolationModeFant))) {
                    source = scaler;
                } else {
                    outW = srcW;
                    outH = srcH;
                }
            }
        }

        img.width = outW;
        img.height = outH;
        img.pixels.resize(static_cast<size_t>(outW) * outH * 4);
        if (SUCCEEDED(source->CopyPixels(nullptr, outW * 4, static_cast<UINT>(img.pixels.size()), img.pixels.data()))) {
            return img;
        }
        img = DecodedImage{};
    }
    return img;
}

void DecodeAssetsAsync(float dpiScale) {
    if (dpiScale < 1.0f) dpiScale = 1.0f;
    std::thread([dpiScale]() {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ComPtr<IWICImagingFactory> wic;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) {
            UINT logoMaxW = static_cast<UINT>(std::lround(240.0f * dpiScale));
            UINT logoMaxH = static_cast<UINT>(std::lround(28.0f * dpiScale));
            UINT iconPx = static_cast<UINT>(std::lround(13.0f * dpiScale));
            UINT discMaxW = static_cast<UINT>(std::lround(520.0f * dpiScale));
            UINT discMaxH = static_cast<UINT>(std::lround(120.0f * dpiScale));

            DecodedAssetBundle bundle;
            bundle.bg = DecodePakImageOnWorker(wic.Get(), {"background.jpg", "background.jpeg", "background.png", "background.webp"});
            bundle.logo = DecodePakImageOnWorker(wic.Get(), {"logo.png", "logo.webp", "logo.jpg", "logo.jpeg"}, logoMaxW, logoMaxH);
            bundle.discordBg = DecodePakImageOnWorker(wic.Get(), {"discord-bg.png", "discord-bg.jpg", "discord-bg.jpeg", "discord-bg.webp"}, discMaxW, discMaxH);
            bundle.iconDl = DecodePakImageOnWorker(wic.Get(), {"icon-download.png", "icon-download.webp"}, iconPx, iconPx);
            bundle.iconFriends = DecodePakImageOnWorker(wic.Get(), {"icon-friends.png", "icon-friends.webp"}, iconPx, iconPx);
            bundle.iconSettings = DecodePakImageOnWorker(wic.Get(), {"icon-settings.png", "icon-settings.webp"}, iconPx, iconPx);

            {
                std::lock_guard<std::mutex> lock(g_assetsMutex);
                g_decodedAssets = std::move(bundle);
                g_assetsDecoded = true;
                g_bitmapsUploaded = false;
            }
            if (g_hwnd) PostMessageW(g_hwnd, WM_APP_ASSETS_READY, 0, 0);
        }
        wic.Reset();
        if (SUCCEEDED(hr)) CoUninitialize();
    }).detach();
}

ComPtr<ID2D1Bitmap> UploadDecodedBitmap(const DecodedImage& img) {
    if (!g_rt || !img.Valid()) return nullptr;
    ComPtr<ID2D1Bitmap> bmp;
    D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    g_rt->CreateBitmap(D2D1::SizeU(img.width, img.height), img.pixels.data(), img.width * 4, props, &bmp);
    return bmp;
}

void UploadBitmapsIfReady() {
    if (!g_rt || g_bitmapsUploaded) return;
    std::lock_guard<std::mutex> lock(g_assetsMutex);
    if (!g_assetsDecoded) return;

    g_bmpBg = UploadDecodedBitmap(g_decodedAssets.bg);
    g_bmpLogo = UploadDecodedBitmap(g_decodedAssets.logo);
    g_bmpDiscordBg = UploadDecodedBitmap(g_decodedAssets.discordBg);
    g_bmpIconDl = UploadDecodedBitmap(g_decodedAssets.iconDl);
    g_bmpIconFriends = UploadDecodedBitmap(g_decodedAssets.iconFriends);
    g_bmpIconSettings = UploadDecodedBitmap(g_decodedAssets.iconSettings);
    g_bitmapsUploaded = true;
}

void LoadCareerFromDisk() {
    g_career = CareerData{};
    g_career.who = g_winUser;
    g_storageRoot = JsonVal::MakeObject();

    std::string raw = ReadTextFile(fs::path(g_dataDir) / L"game_storage.json");
    if (raw.empty()) return;

    JsonVal root;
    if (!mini_json::Parse(raw, root) || !root.IsObject()) return;
    g_storageRoot = root;

    if (const JsonVal* who = root.Get("who")) {
        std::string w = who->AsString();
        if (!w.empty()) g_career.who = Utf8ToWide(w);
    }

    if (const JsonVal* prefsOuter = root.Get("prefs")) {
        if (const JsonVal* prefsInner = prefsOuter->Get("prefs")) {
            if (const JsonVal* reg = prefsInner->Get("region")) {
                std::string r = reg->AsString();
                if (!r.empty()) g_career.region = r;
            }
        }
    }

    if (const JsonVal* c = root.Get("career"); c && c->IsObject()) {
        int64_t soloW = c->Get("wins") ? c->Get("wins")->AsInt() : 0;
        int64_t soloK = c->Get("kills") ? c->Get("kills")->AsInt() : 0;
        int64_t soloM = c->Get("matches") ? c->Get("matches")->AsInt() : 0;
        int64_t soloS = c->Get("seconds") ? c->Get("seconds")->AsInt() : 0;
        int64_t xp = c->Get("xp") ? c->Get("xp")->AsInt() : 0;

        int64_t totW = soloW, totK = soloK, totM = soloM, totS = soloS;
        int64_t duoW = 0, duoK = 0, duoM = 0;
        int64_t sqW = 0, sqK = 0, sqM = 0;

        if (const JsonVal* teams = c->Get("teams"); teams && teams->IsObject()) {
            for (const auto& kv : teams->obj) {
                if (!kv.second.IsObject()) continue;
                int64_t w = kv.second.Get("wins") ? kv.second.Get("wins")->AsInt() : 0;
                int64_t k = kv.second.Get("kills") ? kv.second.Get("kills")->AsInt() : 0;
                int64_t m = kv.second.Get("matches") ? kv.second.Get("matches")->AsInt() : 0;
                int64_t s = kv.second.Get("seconds") ? kv.second.Get("seconds")->AsInt() : 0;
                totW += w;
                totK += k;
                totM += m;
                totS += s;
                if (kv.first == "2") { duoW = w; duoK = k; duoM = m; }
                else if (kv.first == "4") { sqW = w; sqK = k; sqM = m; }
            }
        }

        g_career.valid = true;
        g_career.wins = totW;
        g_career.kills = totK;
        g_career.matches = totM;
        g_career.xp = xp;
        g_career.seconds = totS;
        g_career.tipWins = L"Solo: " + std::to_wstring(soloW) + L" | Duo: " + std::to_wstring(duoW) + L" | Squad: " + std::to_wstring(sqW);
        g_career.tipKills = L"Solo: " + std::to_wstring(soloK) + L" | Duo: " + std::to_wstring(duoK) + L" | Squad: " + std::to_wstring(sqK);
        g_career.tipMatches = L"Solo: " + std::to_wstring(soloM) + L" | Duo: " + std::to_wstring(duoM) + L" | Squad: " + std::to_wstring(sqM);
    }
    g_layoutDirty = true;
}

// ---------------------------------------------------------------------------
// Background workers: sync, prewarm, server ping, updater, client launch
// ---------------------------------------------------------------------------
void SpawnStorageSyncAsync() {
    if (g_clientRunning.load()) return;
    if (g_syncInFlight.exchange(true)) return;

    std::thread([]() {
        std::wstring selfPath = GetExePath();
        std::wstring cmd = L"\"" + selfPath + L"\" --sync";

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi{};

        if (CreateProcessW(
                selfPath.c_str(), cmd.data(),
                nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                g_exeDir.c_str(), &si, &pi)) {
            CloseHandle(pi.hThread);
            {
                std::lock_guard<std::mutex> lock(g_syncMutex);
                g_syncProcess = pi.hProcess;
            }
            WaitForSingleObject(pi.hProcess, 7000);
            {
                std::lock_guard<std::mutex> lock(g_syncMutex);
                g_syncProcess = nullptr;
            }
            CloseHandle(pi.hProcess);
        }

        g_syncInFlight.store(false);
        if (g_hwnd) PostMessageW(g_hwnd, WM_APP_STORAGE_UPDATED, 0, 0);
    }).detach();
}

void WaitForSyncIfRunning() {
    HANDLE h = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_syncMutex);
        if (g_syncProcess) {
            DuplicateHandle(GetCurrentProcess(), g_syncProcess, GetCurrentProcess(), &h, SYNCHRONIZE, FALSE, 0);
        }
    }
    if (h) {
        WaitForSingleObject(h, 5000);
        CloseHandle(h);
    }
}

HWND FindClientWindowByPid(DWORD targetPid) {
    struct Search { DWORD pid; HWND found; } s{targetPid, nullptr};
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* ctx = reinterpret_cast<Search*>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != ctx->pid) return TRUE;
        wchar_t cls[64]{};
        GetClassNameW(hwnd, cls, 64);
        if (wcscmp(cls, CLIENT_WND_CLASS) == 0) {
            ctx->found = hwnd;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&s));
    return s.found;
}

void PrewarmGameClientAsync() {
    if (g_clientRunning.load() || g_launcherClosing) return;

    std::lock_guard<std::mutex> lock(g_prewarmMutex);
    if (g_prewarmProcess) {
        if (WaitForSingleObject(g_prewarmProcess, 0) == WAIT_TIMEOUT) return;
        CloseHandle(g_prewarmProcess);
        g_prewarmProcess = nullptr;
        g_prewarmPid = 0;
    }

    std::wstring selfPath = GetExePath();
    std::wstring cmd = L"\"" + selfPath + L"\" --client --prewarm --parent-pid " +
        std::to_wstring(GetCurrentProcessId());

    // no STARTF_USESHOWWINDOW so RevealAndStartGame's ShowWindow isn't forced to SW_HIDE
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    if (CreateProcessW(
            selfPath.c_str(), cmd.data(),
            nullptr, nullptr, FALSE, 0, nullptr,
            g_exeDir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        g_prewarmProcess = pi.hProcess;
        g_prewarmPid = pi.dwProcessId;
    }
}

void StopIdlePrewarmClient() {
    HANDLE hProc = nullptr;
    DWORD pid = 0;
    {
        std::lock_guard<std::mutex> lock(g_prewarmMutex);
        hProc = g_prewarmProcess;
        pid = g_prewarmPid;
        g_prewarmProcess = nullptr;
        g_prewarmPid = 0;
    }
    if (!hProc) return;

    HWND hClient = FindClientWindowByPid(pid);
    if (hClient) {
        PostMessageW(hClient, WM_CLOSE, 0, 0);
    } else {
        TerminateProcess(hProc, 0);
    }
    CloseHandle(hProc);
}

bool HasHeaderValueCI(HINTERNET hRequest, DWORD queryFlag, LPCWSTR customName, const std::wstring& needleLower) {
    DWORD size = 0;
    WinHttpQueryHeaders(hRequest, queryFlag, customName, WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) return false;

    std::wstring buf(size / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(hRequest, queryFlag, customName, buf.data(), &size, WINHTTP_NO_HEADER_INDEX)) {
        return false;
    }
    if (needleLower.empty()) return !buf.empty();
    std::transform(buf.begin(), buf.end(), buf.begin(), ::towlower);
    return buf.find(needleLower) != std::wstring::npos;
}

void CheckServerStatusAsync() {
    if (g_pingInFlight.exchange(true)) return;

    std::thread([]() {
        bool online = false;
        int pingMs = -1;

        auto start = std::chrono::steady_clock::now();
        HINTERNET hSession = WinHttpOpen(
            L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 Chrome/134.0.0.0 Safari/537.36",
            WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0);

        if (hSession) {
            WinHttpSetTimeouts(hSession, 4000, 4000, 4000, 4000);
            HINTERNET hConnect = WinHttpConnect(hSession, L"fortwebgame.net", INTERNET_DEFAULT_HTTPS_PORT, 0);
            if (hConnect) {
                HINTERNET hRequest = WinHttpOpenRequest(
                    hConnect, L"GET", L"/", nullptr,
                    WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                    WINHTTP_FLAG_SECURE);

                if (hRequest) {
                    if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                        WinHttpReceiveResponse(hRequest, nullptr)) {
                        DWORD statusCode = 0;
                        DWORD statusSize = sizeof(statusCode);
                        WinHttpQueryHeaders(
                            hRequest,
                            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX,
                            &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);

                        bool hasCloudflare =
                            HasHeaderValueCI(hRequest, WINHTTP_QUERY_SERVER, WINHTTP_HEADER_NAME_BY_INDEX, L"cloudflare") ||
                            HasHeaderValueCI(hRequest, WINHTTP_QUERY_CUSTOM, L"cf-ray", L"");

                        if (hasCloudflare && statusCode >= 200 && statusCode < 500) {
                            online = true;
                            auto elapsed = std::chrono::steady_clock::now() - start;
                            pingMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
                        }
                    }
                    WinHttpCloseHandle(hRequest);
                }
                WinHttpCloseHandle(hConnect);
            }
            WinHttpCloseHandle(hSession);
        }

        g_pingInFlight.store(false);
        if (g_hwnd) {
            PostMessageW(g_hwnd, WM_APP_SERVER_STATUS, online ? 1 : 0, static_cast<LPARAM>(pingMs));
        }
    }).detach();
}

void CheckForUpdatesAsync(bool manual) {
    if (g_updateChecking.exchange(true)) return;
    if (manual) {
        g_updateUiState = "checking";
        g_updateSettingsMsg = GetUiStrings(g_settings.language).checkingUpdate;
        RequestRepaint(false);
    }

    std::thread([manual]() {
        UpdateCheckResult res = updater::CheckForUpdate();
        {
            std::lock_guard<std::mutex> lock(g_updateMutex);
            g_lastUpdate = res;
        }
        g_updateChecking.store(false);
        if (g_hwnd) PostMessageW(g_hwnd, WM_APP_UPDATE_CHECKED, manual ? 1 : 0, 0);
    }).detach();
}

void StartUpdateDownloadAsync() {
    if (g_updateDownloading.exchange(true)) return;

    std::string url;
    {
        std::lock_guard<std::mutex> lock(g_updateMutex);
        url = g_lastUpdate.downloadUrl;
    }
    if (url.empty()) {
        g_updateDownloading.store(false);
        return;
    }

    g_updateUiState = "downloading";
    g_updateProgress = 0;
    RequestRepaint(true);

    std::thread([url]() {
        bool isSetup = false;
        {
            std::lock_guard<std::mutex> lock(g_updateMutex);
            isSetup = g_lastUpdate.isInstaller;
        }
        wchar_t tempDir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tempDir);
        fs::path dest = fs::path(tempDir) / (isSetup
            ? std::wstring(L"FortWeb-Setup-Update.exe")
            : (L"FortWebLauncher_update_" + std::to_wstring(GetCurrentProcessId()) + L".exe"));

        std::string err;
        bool ok = updater::DownloadUpdateFile(
            url, dest,
            [](int pct) {
                if (g_hwnd) PostMessageW(g_hwnd, WM_APP_UPDATE_PROGRESS, static_cast<WPARAM>(pct), 0);
            },
            err);

        g_updateDownloading.store(false);
        if (ok) {
            {
                std::lock_guard<std::mutex> lock(g_updateMutex);
                g_downloadedUpdatePath = dest.wstring();
            }
            if (g_hwnd) PostMessageW(g_hwnd, WM_APP_UPDATE_READY, 0, 0);
        } else {
            {
                std::lock_guard<std::mutex> lock(g_updateMutex);
                g_updateError = err;
            }
            if (g_hwnd) PostMessageW(g_hwnd, WM_APP_UPDATE_FAILED, 0, 0);
        }
    }).detach();
}

void LaunchGameClient() {
    if (g_clientRunning.exchange(true)) return;

    UpdateMusicTarget(320.0f);
    g_errorBannerMsg.clear();
    RequestRepaint(true);

    if (g_settings.hideAfterLaunch) {
        g_hiddenForGame = true;
        ShowWindow(g_hwnd, SW_HIDE);
    }

    std::thread([]() {
        WaitForSyncIfRunning();

        HANDLE hProcess = nullptr;
        DWORD pid = 0;
        {
            std::lock_guard<std::mutex> lock(g_prewarmMutex);
            hProcess = g_prewarmProcess;
            pid = g_prewarmPid;
            g_prewarmProcess = nullptr;
            g_prewarmPid = 0;
        }

        bool wokePrewarm = false;
        if (hProcess && WaitForSingleObject(hProcess, 0) == WAIT_TIMEOUT) {
            HWND hClient = nullptr;
            for (int i = 0; i < 20 && !hClient; ++i) {
                hClient = FindClientWindowByPid(pid);
                if (!hClient) Sleep(25);
            }
            if (hClient) {
                AllowSetForegroundWindow(pid);
                PostMessageW(hClient, WM_APP_START_GAME, 0, 0);
                wokePrewarm = true;
            } else {
                CloseHandle(hProcess);
                hProcess = nullptr;
            }
        } else if (hProcess) {
            CloseHandle(hProcess);
            hProcess = nullptr;
        }

        if (!wokePrewarm) {
            std::wstring selfPath = GetExePath();
            std::wstring cmd = L"\"" + selfPath + L"\" --client";

            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};

            if (!CreateProcessW(
                    selfPath.c_str(), cmd.data(),
                    nullptr, nullptr, FALSE, 0, nullptr,
                    g_exeDir.c_str(), &si, &pi)) {
                g_clientRunning.store(false);
                if (g_hwnd) PostMessageW(g_hwnd, WM_APP_CLIENT_EXITED, 1, 0);
                return;
            }

            CloseHandle(pi.hThread);
            hProcess = pi.hProcess;
        }

        WaitForSingleObject(hProcess, INFINITE);
        CloseHandle(hProcess);

        g_clientRunning.store(false);
        if (g_hwnd) PostMessageW(g_hwnd, WM_APP_CLIENT_EXITED, 0, 0);
    }).detach();
}

void SaveRegionPreference(const std::string& regionCode) {
    g_career.region = regionCode;

    WriteTextFileAtomic(fs::path(g_dataDir) / L"pending_prefs.json", "{\"region\":\"" + JsonEscape(regionCode) + "\"}");

    if (!g_storageRoot.IsObject()) g_storageRoot = JsonVal::MakeObject();
    g_storageRoot.EnsureObject("prefs").EnsureObject("prefs").obj["region"] = JsonVal::MakeString(regionCode);
    WriteTextFileAtomic(fs::path(g_dataDir) / L"game_storage.json", mini_json::Serialize(g_storageRoot));

    const auto& s = GetUiStrings(g_settings.language);
    g_prefsStatusMsg = g_clientRunning.load() ? s.savedNext : s.savedSync;

    if (!g_clientRunning.load()) {
        StopIdlePrewarmClient();
        SpawnStorageSyncAsync();
    }
}

void UpdateMusicVolumeFromMouseX(float mouseDipX) {
    const D2D1_RECT_F& tr = g_layout.musicSliderTrack;
    float w = tr.right - tr.left;
    if (w <= 1.0f) return;
    float pct = std::clamp((mouseDipX - tr.left) / w, 0.0f, 1.0f);
    pct = std::round(pct * 100.0f) / 100.0f;
    g_settings.musicVolume = pct;
    g_music.SetUserVolume(pct, ShouldMusicPlay());
    RequestRepaint(false);
}

// ---------------------------------------------------------------------------
// Direct2D / DirectWrite / Geometry initialization
// ---------------------------------------------------------------------------
void BuildDiscordClydeGeometry() {
    ComPtr<ID2D1PathGeometry> body;
    if (FAILED(g_d2dFactory->CreatePathGeometry(&body))) return;

    ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(body->Open(&sink))) {
        sink->SetFillMode(D2D1_FILL_MODE_ALTERNATE);
        sink->BeginFigure(D2D1::Point2F(20.317f, 4.370f), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(15.432f, 2.855f), D2D1::SizeF(19.791f, 19.791f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(15.353f, 2.892f), D2D1::SizeF(0.074f, 0.074f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(15.143f, 3.267f), D2D1::Point2F(14.909f, 3.756f), D2D1::Point2F(14.745f, 4.142f)));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(9.258f, 4.142f), D2D1::SizeF(18.270f, 18.270f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(8.641f, 2.892f), D2D1::SizeF(12.640f, 12.640f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(8.562f, 2.855f), D2D1::SizeF(0.077f, 0.077f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(3.677f, 4.370f), D2D1::SizeF(19.736f, 19.736f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(3.645f, 4.397f), D2D1::SizeF(0.070f, 0.070f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(0.533f, 9.046f), D2D1::Point2F(-0.320f, 13.580f), D2D1::Point2F(0.099f, 18.057f)));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(0.130f, 18.114f), D2D1::SizeF(0.082f, 0.082f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(6.123f, 21.144f), D2D1::SizeF(19.900f, 19.900f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(6.207f, 21.116f), D2D1::SizeF(0.078f, 0.078f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(6.669f, 20.486f), D2D1::Point2F(7.081f, 19.821f), D2D1::Point2F(7.433f, 19.122f)));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(7.392f, 19.016f), D2D1::SizeF(0.076f, 0.076f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(5.520f, 18.124f), D2D1::SizeF(13.107f, 13.107f), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(5.512f, 17.996f), D2D1::SizeF(0.077f, 0.077f), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(5.884f, 17.704f), D2D1::SizeF(10.200f, 10.200f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(5.961f, 17.694f), D2D1::SizeF(0.074f, 0.074f), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(9.889f, 19.487f), D2D1::Point2F(14.141f, 19.487f), D2D1::Point2F(18.023f, 17.694f)));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(18.101f, 17.704f), D2D1::SizeF(0.074f, 0.074f), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(18.221f, 17.802f), D2D1::Point2F(18.347f, 17.902f), D2D1::Point2F(18.474f, 17.996f)));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(18.468f, 18.123f), D2D1::SizeF(0.077f, 0.077f), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(16.595f, 19.015f), D2D1::SizeF(12.299f, 12.299f), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(16.554f, 19.122f), D2D1::SizeF(0.077f, 0.077f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(16.914f, 19.820f), D2D1::Point2F(17.326f, 20.484f), D2D1::Point2F(17.779f, 21.115f)));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(17.863f, 21.143f), D2D1::SizeF(0.076f, 0.076f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(23.865f, 18.113f), D2D1::SizeF(19.839f, 19.839f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(23.897f, 18.059f), D2D1::SizeF(0.077f, 0.077f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(24.397f, 12.882f), D2D1::Point2F(23.059f, 8.385f), D2D1::Point2F(20.348f, 4.399f)));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(20.317f, 4.371f), D2D1::SizeF(0.061f, 0.061f), 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
    }

    ComPtr<ID2D1EllipseGeometry> leftEye;
    ComPtr<ID2D1EllipseGeometry> rightEye;
    g_d2dFactory->CreateEllipseGeometry(D2D1::Ellipse(D2D1::Point2F(8.020f, 12.911f), 2.157f, 2.419f), &leftEye);
    g_d2dFactory->CreateEllipseGeometry(D2D1::Ellipse(D2D1::Point2F(15.995f, 12.911f), 2.157f, 2.419f), &rightEye);

    if (body && leftEye && rightEye) {
        ID2D1Geometry* parts[3] = {body.Get(), leftEye.Get(), rightEye.Get()};
        g_d2dFactory->CreateGeometryGroup(D2D1_FILL_MODE_ALTERNATE, parts, 3, &g_discordGeo);
    }
}

void BuildRadarPylonGeometry() {
    if (FAILED(g_d2dFactory->CreatePathGeometry(&g_radarPylonGeo))) return;
    ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(g_radarPylonGeo->Open(&sink))) {
        // origin (0,0) sits at the tower apex so signal circle centers cleanly at (0,0)
        sink->BeginFigure(D2D1::Point2F(0.0f, 0.0f), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(D2D1::Point2F(44.0f, 74.0f));
        sink->AddLine(D2D1::Point2F(-44.0f, 74.0f));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
    }
}

void CreateTextFormat(
    ComPtr<IDWriteTextFormat>& out,
    float size,
    DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL,
    DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
    DWRITE_PARAGRAPH_ALIGNMENT valign = DWRITE_PARAGRAPH_ALIGNMENT_NEAR,
    bool wrap = false) {
    g_dwriteFactory->CreateTextFormat(
        L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        size, L"", &out);
    if (out) {
        out->SetTextAlignment(align);
        out->SetParagraphAlignment(valign);
        out->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    }
}

bool InitDeviceIndependentResources() {
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, g_d2dFactory.GetAddressOf()))) {
        return false;
    }
    if (FAILED(DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(g_dwriteFactory.GetAddressOf())))) {
        return false;
    }

    BuildDiscordClydeGeometry();
    BuildRadarPylonGeometry();

    CreateTextFormat(g_fmtTitle, 27.0f, DWRITE_FONT_WEIGHT_EXTRA_BOLD);
    CreateTextFormat(g_fmtBody, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true);
    CreateTextFormat(g_fmtSmall, 11.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true);
    CreateTextFormat(g_fmtSmallBold, 12.0f, DWRITE_FONT_WEIGHT_BOLD);
    CreateTextFormat(g_fmtTinyBold, 10.0f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    CreateTextFormat(g_fmtLaunch, 21.0f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    CreateTextFormat(g_fmtBtn, 12.5f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    CreateTextFormat(g_fmtStatVal, 15.0f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    CreateTextFormat(g_fmtStatLbl, 9.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    CreateTextFormat(g_fmtAccount, 11.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    CreateTextFormat(g_fmtSettingsHead, 14.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    CreateTextFormat(g_fmtSelect, 14.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    CreateTextFormat(g_fmtLink, 13.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    CreateTextFormat(g_fmtFooter, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    CreateTextFormat(g_fmtRadarText, 11.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    return true;
}

void DiscardDeviceResources() {
    g_bmpIconSettings.Reset();
    g_bmpIconFriends.Reset();
    g_bmpIconDl.Reset();
    g_bmpDiscordBg.Reset();
    g_bmpLogo.Reset();
    g_bmpBg.Reset();
    g_bitmapsUploaded = false;
    g_fadeLayer.Reset();
    g_brush.Reset();
    g_rt.Reset();
}

bool EnsureDeviceResources(HWND hwnd) {
    if (!g_rt) {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        D2D1_SIZE_U size = D2D1::SizeU(
            static_cast<UINT32>((std::max)(1L, rc.right - rc.left)),
            static_cast<UINT32>((std::max)(1L, rc.bottom - rc.top)));

        D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
            g_dpi, g_dpi);

        if (FAILED(g_d2dFactory->CreateHwndRenderTarget(
                rtProps, D2D1::HwndRenderTargetProperties(hwnd, size, D2D1_PRESENT_OPTIONS_NONE), &g_rt))) {
            return false;
        }

        g_rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        g_rt->CreateSolidColorBrush(HexColor(0xFFFFFF), &g_brush);
        g_rt->CreateLayer(nullptr, &g_fadeLayer);
    }

    UploadBitmapsIfReady();
    return true;
}

float MeasureWrappedTextHeight(IDWriteTextFormat* fmt, const wchar_t* text, float maxWidth) {
    if (!g_dwriteFactory || !fmt || !text || !text[0]) return 0.0f;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(g_dwriteFactory->CreateTextLayout(
            text, static_cast<UINT32>(wcslen(text)), fmt, (std::max)(10.0f, maxWidth), 400.0f, &layout))) {
        return 18.0f;
    }
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    return std::ceil(m.height);
}

float MeasureSingleLineWidth(IDWriteTextFormat* fmt, const std::wstring& text) {
    if (!g_dwriteFactory || !fmt || text.empty()) return 0.0f;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(g_dwriteFactory->CreateTextLayout(
            text.c_str(), static_cast<UINT32>(text.size()), fmt, 800.0f, 60.0f, &layout))) {
        return 40.0f;
    }
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    return std::ceil(m.widthIncludingTrailingWhitespace);
}

void DrawUiText(
    const wchar_t* text,
    UINT32 len,
    IDWriteTextFormat* fmt,
    const D2D1_RECT_F& rect,
    D2D1_COLOR_F color) {
    if (!g_rt || !g_dwriteFactory || !g_brush || !fmt || !text || len == 0) return;
    float w = rect.right - rect.left;
    float h = rect.bottom - rect.top;
    if (w <= 1.0f || h <= 1.0f) return;

    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(g_dwriteFactory->CreateTextLayout(text, len, fmt, w, h, &layout))) return;
    g_brush->SetColor(color);
    g_rt->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout.Get(), g_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

// ---------------------------------------------------------------------------
// Vector icon drawing helpers
// ---------------------------------------------------------------------------
void DrawBitmapCover(ID2D1Bitmap* bmp, const D2D1_RECT_F& dest, float opacity = 1.0f) {
    if (!bmp || opacity <= 0.001f) return;
    D2D1_SIZE_F bs = bmp->GetSize();
    float dw = dest.right - dest.left;
    float dh = dest.bottom - dest.top;
    if (bs.width <= 0 || bs.height <= 0 || dw <= 0 || dh <= 0) return;

    float scale = (std::max)(dw / bs.width, dh / bs.height);
    float sw = dw / scale;
    float sh = dh / scale;
    float sx = (bs.width - sw) * 0.5f;
    float sy = (bs.height - sh) * 0.5f;
    D2D1_RECT_F src = D2D1::RectF(sx, sy, sx + sw, sy + sh);

    g_rt->DrawBitmap(bmp, dest, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, src);
}

void DrawGearIcon(float cx, float cy, float r, D2D1_COLOR_F color) {
    g_brush->SetColor(color);
    constexpr float kPi = 3.14159265f;
    for (int i = 0; i < 8; ++i) {
        float a = i * (kPi / 4.0f);
        float tx = cx + std::cos(a) * r;
        float ty = cy + std::sin(a) * r;
        g_rt->DrawLine(D2D1::Point2F(cx + std::cos(a) * (r * 0.55f), cy + std::sin(a) * (r * 0.55f)),
                       D2D1::Point2F(tx, ty), g_brush.Get(), r * 0.36f);
    }
    g_rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r * 0.58f, r * 0.58f), g_brush.Get(), r * 0.30f);
}

void DrawDownloadIcon(float cx, float cy, D2D1_COLOR_F color) {
    g_brush->SetColor(color);
    g_rt->DrawLine(D2D1::Point2F(cx, cy - 4.5f), D2D1::Point2F(cx, cy + 2.0f), g_brush.Get(), 1.6f);
    g_rt->DrawLine(D2D1::Point2F(cx - 3.2f, cy - 0.8f), D2D1::Point2F(cx, cy + 2.5f), g_brush.Get(), 1.5f);
    g_rt->DrawLine(D2D1::Point2F(cx + 3.2f, cy - 0.8f), D2D1::Point2F(cx, cy + 2.5f), g_brush.Get(), 1.5f);
    g_rt->DrawLine(D2D1::Point2F(cx - 4.5f, cy + 4.5f), D2D1::Point2F(cx + 4.5f, cy + 4.5f), g_brush.Get(), 1.5f);
}

// red circle with crisp white '!' for the topbar update indicator
void DrawUpdateBadge(float cx, float cy) {
    g_brush->SetColor(HexColor(0x2B2B2B));
    g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 6.2f, 6.2f), g_brush.Get());
    g_brush->SetColor(HexColor(0xE54D42));
    g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 5.2f, 5.2f), g_brush.Get());
    g_brush->SetColor(HexColor(0xFFFFFF));
    g_rt->DrawLine(D2D1::Point2F(cx, cy - 2.9f), D2D1::Point2F(cx, cy + 0.4f), g_brush.Get(), 1.45f);
    g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + 2.4f), 0.85f, 0.85f), g_brush.Get());
}

void DrawFriendsIcon(float cx, float cy, D2D1_COLOR_F color) {
    g_brush->SetColor(color);
    g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 1.8f, cy - 2.3f), 2.1f, 2.1f), g_brush.Get());
    g_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 5.2f, cy + 0.8f, cx + 1.6f, cy + 4.6f), 2.2f, 2.2f), g_brush.Get());
    g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 3.0f, cy - 1.6f), 1.6f, 1.6f), g_brush.Get());
    g_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx + 1.4f, cy + 1.1f, cx + 5.6f, cy + 4.6f), 1.8f, 1.8f), g_brush.Get());
}

void DrawUserOnlineIcon(float x, float cy) {
    g_brush->SetColor(HexColor(0x8B8B8B));
    g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 5.0f, cy - 2.5f), 2.5f, 2.5f), g_brush.Get());
    g_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 1.0f, cy + 0.7f, x + 9.0f, cy + 5.2f), 2.5f, 2.5f), g_brush.Get());
    g_brush->SetColor(HexColor(0x52B848));
    g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 9.4f, cy + 3.3f), 2.4f, 2.4f), g_brush.Get());
}

void DrawRefreshIcon(float cx, float cy, D2D1_COLOR_F color) {
    g_brush->SetColor(color);
    g_rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 4.0f, 4.0f), g_brush.Get(), 1.3f);
    g_rt->DrawLine(D2D1::Point2F(cx + 2.5f, cy - 4.2f), D2D1::Point2F(cx + 4.6f, cy - 1.2f), g_brush.Get(), 1.3f);
    g_rt->DrawLine(D2D1::Point2F(cx + 4.6f, cy - 1.2f), D2D1::Point2F(cx + 1.2f, cy - 1.0f), g_brush.Get(), 1.3f);
}

void DrawDiscordClyde(float cx, float cy, float sizePx, D2D1_COLOR_F color) {
    if (!g_discordGeo) return;
    float scale = sizePx / 24.0f;
    D2D1_MATRIX_3X2_F prev;
    g_rt->GetTransform(&prev);
    g_rt->SetTransform(
        D2D1::Matrix3x2F::Translation(-12.0f, -12.0f) *
        D2D1::Matrix3x2F::Scale(scale, scale) *
        D2D1::Matrix3x2F::Translation(cx, cy) *
        prev);
    g_brush->SetColor(color);
    g_rt->FillGeometry(g_discordGeo.Get(), g_brush.Get());
    g_rt->SetTransform(prev);
}

// Friends tab 1: circular avatar outline + dark silhouette + green status dot bottom-left
void DrawFriendsTabAvatarIcon(float cx, float cy, bool active) {
    D2D1_COLOR_F ringCol = HexColor(active ? 0xB8B8B8 : 0x7A7A7A);
    D2D1_COLOR_F fillCol = HexColor(active ? 0x4A4A4A : 0x353535);
    g_brush->SetColor(fillCol);
    g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 12.0f, 12.0f), g_brush.Get());
    g_brush->SetColor(HexColor(0x141414, 0.45f));
    g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 1.0f, cy - 2.5f), 4.2f, 4.5f), g_brush.Get());
    g_brush->SetColor(ringCol);
    g_rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 12.0f, 12.0f), g_brush.Get(), 1.8f);
    g_brush->SetColor(HexColor(0x000000));
    g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 8.5f, cy + 7.5f), 5.6f, 5.6f), g_brush.Get());
    g_brush->SetColor(HexColor(0x4FC128));
    g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 8.5f, cy + 7.5f), 4.6f, 4.6f), g_brush.Get());
}

// Friends tab 2: person silhouette + plus sign
void DrawFriendsTabAddIcon(float cx, float cy, bool active) {
    D2D1_COLOR_F col = HexColor(active ? 0xCFCFCF : 0x828282);
    g_brush->SetColor(col);
    g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 3.5f, cy - 5.5f), 4.4f, 4.8f), g_brush.Get());
    g_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 11.5f, cy + 1.0f, cx + 4.5f, cy + 10.0f), 4.5f, 4.5f), g_brush.Get());
    float px = cx + 8.5f;
    float py = cy + 6.5f;
    g_rt->DrawLine(D2D1::Point2F(px - 4.5f, py), D2D1::Point2F(px + 4.5f, py), g_brush.Get(), 1.8f);
    g_rt->DrawLine(D2D1::Point2F(px, py - 4.5f), D2D1::Point2F(px, py + 4.5f), g_brush.Get(), 1.8f);
}

// Friends tab 3: three horizontal slider tracks with knobs + tiny gear bottom-right
void DrawFriendsTabSettingsIcon(float cx, float cy, bool active) {
    D2D1_COLOR_F col = HexColor(active ? 0xCFCFCF : 0x828282);
    g_brush->SetColor(col);

    g_rt->DrawLine(D2D1::Point2F(cx - 11.0f, cy - 7.0f), D2D1::Point2F(cx + 10.0f, cy - 7.0f), g_brush.Get(), 1.3f);
    g_brush->SetColor(HexColor(0x000000));
    g_rt->FillRectangle(D2D1::RectF(cx - 2.0f, cy - 9.0f, cx + 3.0f, cy - 5.0f), g_brush.Get());
    g_brush->SetColor(col);
    g_rt->DrawRectangle(D2D1::RectF(cx - 2.0f, cy - 9.0f, cx + 3.0f, cy - 5.0f), g_brush.Get(), 1.2f);

    g_rt->DrawLine(D2D1::Point2F(cx - 11.0f, cy - 0.5f), D2D1::Point2F(cx + 1.0f, cy - 0.5f), g_brush.Get(), 1.3f);
    g_brush->SetColor(HexColor(0x000000));
    g_rt->FillRectangle(D2D1::RectF(cx - 8.0f, cy - 2.5f, cx - 3.0f, cy + 1.5f), g_brush.Get());
    g_brush->SetColor(col);
    g_rt->DrawRectangle(D2D1::RectF(cx - 8.0f, cy - 2.5f, cx - 3.0f, cy + 1.5f), g_brush.Get(), 1.2f);

    g_rt->DrawLine(D2D1::Point2F(cx - 11.0f, cy + 6.0f), D2D1::Point2F(cx - 1.0f, cy + 6.0f), g_brush.Get(), 1.3f);
    g_brush->SetColor(HexColor(0x000000));
    g_rt->FillRectangle(D2D1::RectF(cx - 5.5f, cy + 4.0f, cx - 0.5f, cy + 8.0f), g_brush.Get());
    g_brush->SetColor(col);
    g_rt->DrawRectangle(D2D1::RectF(cx - 5.5f, cy + 4.0f, cx - 0.5f, cy + 8.0f), g_brush.Get(), 1.2f);

    DrawGearIcon(cx + 6.5f, cy + 4.5f, 5.2f, col);
}

void DrawChevronDown(float cx, float cy, float size, D2D1_COLOR_F color) {
    g_brush->SetColor(color);
    g_rt->DrawLine(D2D1::Point2F(cx - size, cy - size * 0.45f), D2D1::Point2F(cx, cy + size * 0.55f), g_brush.Get(), 1.4f);
    g_rt->DrawLine(D2D1::Point2F(cx, cy + size * 0.55f), D2D1::Point2F(cx + size, cy - size * 0.45f), g_brush.Get(), 1.4f);
}

// ---------------------------------------------------------------------------
// High-FPS time-based animation step (driven by VSync in message loop)
// ---------------------------------------------------------------------------
void StepAnimations() {
    auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - g_lastFrameTime).count();
    g_lastFrameTime = now;
    dt = std::clamp(dt, 0.0005f, 0.05f);

    if (g_bootPhase == BootPhase::Radar) {
        constexpr float kCycleSec = 1.15f;
        g_radarPulseT += dt / kCycleSec;

        float totalBootSec = std::chrono::duration<float>(now - g_bootStartTime).count();
        bool loadingDone = g_bitmapsUploaded && (g_serverChecked || totalBootSec >= 0.95f);

        // wait until the expanding radar signal sizes out & fades away before fading out radar
        if (loadingDone && g_radarPulseT >= 0.84f) {
            g_bootPhase = BootPhase::RadarFadeOut;
            g_phaseElapsed = 0.0f;
            g_radarAlpha = 1.0f;
        } else if (g_radarPulseT >= 1.0f) {
            g_radarPulseT = std::fmod(g_radarPulseT, 1.0f);
        }
    } else if (g_bootPhase == BootPhase::RadarFadeOut) {
        g_phaseElapsed += dt;
        float t = std::clamp(g_phaseElapsed / 0.22f, 0.0f, 1.0f);
        g_radarAlpha = 1.0f - EaseOutCubic(t);
        if (t >= 1.0f) {
            g_radarAlpha = 0.0f;
            g_bootPhase = BootPhase::BgFadeIn;
            g_phaseElapsed = 0.0f;
            g_bgAlpha = 0.0f;
            g_uiAlpha = 0.0f;
            if (!g_musicFadeStarted) {
                g_musicFadeStarted = true;
                UpdateMusicTarget(900.0f);
            }
        }
    } else if (g_bootPhase == BootPhase::BgFadeIn) {
        g_phaseElapsed += dt;
        float t = std::clamp(g_phaseElapsed / 0.36f, 0.0f, 1.0f);
        g_bgAlpha = EaseOutCubic(t);
        if (t >= 1.0f) {
            g_bgAlpha = 1.0f;
            g_bootPhase = BootPhase::UiFadeIn;
            g_phaseElapsed = 0.0f;
            g_uiAlpha = 0.0f;
        }
    } else if (g_bootPhase == BootPhase::UiFadeIn) {
        g_phaseElapsed += dt;
        float t = std::clamp(g_phaseElapsed / 0.28f, 0.0f, 1.0f);
        g_uiAlpha = EaseOutCubic(t);
        if (t >= 1.0f) {
            g_uiAlpha = 1.0f;
            g_bootPhase = BootPhase::Ready;
        }
    }

    // frame-rate independent exponential smoothing for 60/144/240Hz drawer motion
    float targetDrawer = g_settingsOpen ? 1.0f : 0.0f;
    float diff = targetDrawer - g_drawerProgress;
    if (std::fabs(diff) <= 0.001f) {
        if (g_drawerProgress != targetDrawer) {
            g_drawerProgress = targetDrawer;
            g_layoutDirty = true;
        }
    } else {
        float k = 1.0f - std::exp(-20.0f * dt);
        g_drawerProgress += diff * k;
        g_layoutDirty = true;
    }
}

// ---------------------------------------------------------------------------
// Layout computation (cached bio metrics -> zero DirectWrite allocs during slide)
// ---------------------------------------------------------------------------
void ComputeLayout() {
    LayoutRects& L = g_layout;
    L = LayoutRects{};

    const float W = g_widthDip;
    const float H = g_heightDip;
    const auto& S = GetUiStrings(g_settings.language);

    L.topbar = D2D1::RectF(0, 0, W, 44.0f);
    float rx = W - 4.0f;
    L.btnClose = D2D1::RectF(rx - 28.0f, 0, rx, 22.0f); rx -= 28.0f;
    L.btnMax = D2D1::RectF(rx - 28.0f, 0, rx, 22.0f); rx -= 28.0f;
    L.btnMin = D2D1::RectF(rx - 28.0f, 0, rx, 22.0f); rx -= 30.0f;
    L.btnSettings = D2D1::RectF(rx - 34.0f, 0, rx, 22.0f);
    L.btnDownloads = D2D1::RectF(L.btnSettings.left - 68.0f, 0, L.btnSettings.left - 34.0f, 22.0f);
    L.btnFriends = D2D1::RectF(L.btnSettings.left - 34.0f, 0, L.btnSettings.left, 22.0f);

    float panelW = std::clamp(W * 0.415f, 380.0f, 480.0f);
    L.leftPanel = D2D1::RectF(0, 44.0f, panelW, H);

    const float padX = 38.0f;
    const float contentW = panelW - padX * 2.0f;

    if (g_cachedBioLang != g_settings.language || std::fabs(g_cachedBioWidth - contentW) > 0.5f) {
        g_cachedBioLang = g_settings.language;
        g_cachedBioWidth = contentW;
        g_cachedHDesc1 = MeasureWrappedTextHeight(g_fmtBody.Get(), S.desc1, contentW);
        g_cachedHDesc2 = MeasureWrappedTextHeight(g_fmtBody.Get(), S.desc2, contentW);
        g_cachedHDisc = MeasureWrappedTextHeight(g_fmtSmall.Get(), S.disclaimer, contentW);
    }
    L.hDesc1 = g_cachedHDesc1;
    L.hDesc2 = g_cachedHDesc2;
    L.hDisc = g_cachedHDisc;

    float hTitle = 32.0f;
    float hServer = 18.0f;
    float hLaunch = 68.0f;
    float hDiscord = 42.0f;
    float hCard = g_career.valid ? 84.0f : 104.0f;
    float hErr = g_errorBannerMsg.empty() ? 0.0f : 34.0f;

    float totalH = hTitle + 14.0f + L.hDesc1 + 12.0f + L.hDesc2 + 12.0f + L.hDisc + 14.0f
                 + hServer + 10.0f
                 + hLaunch + 10.0f + hDiscord + 12.0f + hCard
                 + (hErr > 0 ? (10.0f + hErr) : 0.0f);

    float availH = H - 44.0f;
    float y = 44.0f + (std::max)(18.0f, (availH - totalH) * 0.5f);

    y += hTitle + 14.0f + L.hDesc1 + 12.0f + L.hDesc2 + 12.0f + L.hDisc + 14.0f;

    L.serverRow = D2D1::RectF(padX, y, padX + contentW, y + hServer);
    y += hServer + 10.0f;

    float gearW = 52.0f;
    L.btnLaunch = D2D1::RectF(padX, y, padX + contentW - gearW, y + hLaunch);
    L.btnLaunchGear = D2D1::RectF(L.btnLaunch.right, y, padX + contentW, y + hLaunch);
    y += hLaunch + 10.0f;

    L.btnDiscord = D2D1::RectF(padX, y, padX + contentW, y + hDiscord);
    y += hDiscord + 12.0f;

    L.profileCard = D2D1::RectF(padX, y, padX + contentW, y + hCard);
    L.btnSyncMini = D2D1::RectF(L.profileCard.right - 28.0f, y + 6.0f, L.profileCard.right - 8.0f, y + 26.0f);

    float gridX = padX + 10.0f;
    float gridY = y + 28.0f;
    float gap = 6.0f;
    float cellW = (contentW - 20.0f - gap * 3.0f) / 4.0f;
    float cellH = 44.0f;
    L.statWins = D2D1::RectF(gridX, gridY, gridX + cellW, gridY + cellH);
    L.statKills = D2D1::RectF(gridX + (cellW + gap), gridY, gridX + cellW * 2 + gap, gridY + cellH);
    L.statMatches = D2D1::RectF(gridX + (cellW + gap) * 2, gridY, gridX + cellW * 3 + gap * 2, gridY + cellH);
    L.statXp = D2D1::RectF(gridX + (cellW + gap) * 3, gridY, gridX + cellW * 4 + gap * 3, gridY + cellH);
    y += hCard;

    if (hErr > 0) {
        y += 10.0f;
        L.errorBanner = D2D1::RectF(padX, y, padX + contentW, y + hErr);
    }

    float drawerW = std::clamp(W * 0.395f, 350.0f, 440.0f);
    float offset = (1.0f - g_drawerProgress) * drawerW;
    float dx = W - drawerW + offset;
    L.drawer = D2D1::RectF(dx, 44.0f, dx + drawerW, H);

    if (g_drawerProgress > 0.005f) {
        L.settingsBack = D2D1::RectF(dx + 16.0f, 44.0f + 12.0f, dx + 48.0f, 44.0f + 42.0f);
        float sx = dx + 28.0f;
        float innerW = drawerW - 56.0f;

        if (g_drawerMode == DrawerMode::Settings) {
            float selW = innerW * 0.88f;
            float sy = 44.0f + 50.0f + 16.0f;

            L.dropLanguage = D2D1::RectF(sx, sy + 16.0f, sx + selW, sy + 52.0f);
            sy += 86.0f;

            L.dropRegion = D2D1::RectF(sx, sy + 16.0f, sx + selW, sy + 52.0f);
            sy += 72.0f;

            L.musicSliderHit = D2D1::RectF(sx, sy + 14.0f, sx + selW, sy + 38.0f);
            L.musicSliderTrack = D2D1::RectF(sx, sy + 24.0f, sx + selW, sy + 28.0f);
            sy += 48.0f;

            L.chkHide = D2D1::RectF(sx, sy, sx + innerW, sy + 22.0f);
            sy += 38.0f;

            L.linkOpenDir = D2D1::RectF(sx, sy, sx + innerW, sy + 22.0f); sy += 25.0f;
            L.linkOpenAppData = D2D1::RectF(sx, sy, sx + innerW, sy + 22.0f); sy += 25.0f;
            L.linkSyncData = D2D1::RectF(sx, sy, sx + innerW, sy + 22.0f); sy += 25.0f;
            L.linkCheckUpdate = D2D1::RectF(sx, sy, sx + innerW, sy + 22.0f);

            if (g_openDropdown == OpenDropdown::Language) {
                float itemH = 26.0f;
                float menuH = itemH * kLangOptionCount;
                float top = L.dropLanguage.bottom;
                if (top + menuH > H - 10.0f) top = (std::max)(50.0f, H - 10.0f - menuH);
                L.dropdownMenu = D2D1::RectF(L.dropLanguage.left, top, L.dropLanguage.right, top + menuH);
                for (int i = 0; i < kLangOptionCount; ++i) {
                    L.dropdownItems.push_back(D2D1::RectF(L.dropdownMenu.left, top + i * itemH, L.dropdownMenu.right, top + (i + 1) * itemH));
                }
            } else if (g_openDropdown == OpenDropdown::Region) {
                float itemH = 32.0f;
                float menuH = itemH * kRegionOptionCount;
                float top = L.dropRegion.bottom;
                L.dropdownMenu = D2D1::RectF(L.dropRegion.left, top, L.dropRegion.right, top + menuH);
                for (int i = 0; i < kRegionOptionCount; ++i) {
                    L.dropdownItems.push_back(D2D1::RectF(L.dropdownMenu.left, top + i * itemH, L.dropdownMenu.right, top + (i + 1) * itemH));
                }
            }
        } else if (g_drawerMode == DrawerMode::Friends) {
            float tabW = drawerW / 3.0f;
            float tabTop = 44.0f;
            float tabBot = 44.0f + 58.0f;
            L.friendsTabs[0] = D2D1::RectF(dx, tabTop, dx + tabW, tabBot);
            L.friendsTabs[1] = D2D1::RectF(dx + tabW, tabTop, dx + tabW * 2.0f, tabBot);
            L.friendsTabs[2] = D2D1::RectF(dx + tabW * 2.0f, tabTop, dx + drawerW, tabBot);
        } else {
            // Updates drawer layout
            float sy = 44.0f + 50.0f + 22.0f;
            bool hasUpdate = (g_updateUiState == "available" || g_updateUiState == "downloading");

            if (hasUpdate) {
                // Current version row (50px) + divider (18px) + New version block (54px) + "WHAT'S NEW" label (20px)
                float notesTop = sy + 142.0f;
                float footerReserve = 148.0f;
                float notesBottom = (std::max)(notesTop + 80.0f, H - footerReserve);
                L.notesBox = D2D1::RectF(sx, notesTop, sx + innerW, notesBottom);

                float btnY = notesBottom + 14.0f;
                L.btnDrawerDownload = D2D1::RectF(sx, btnY, sx + innerW, btnY + 42.0f);
                if (g_updateUiState == "downloading") {
                    L.drawerProgressTrack = D2D1::RectF(sx, btnY + 48.0f, sx + innerW, btnY + 53.0f);
                } else {
                    L.btnDrawerCheckUpdate = D2D1::RectF(sx, btnY + 50.0f, sx + innerW, btnY + 72.0f);
                }
            } else {
                // Up to date / Checking / Error state
                float btnY = sy + 128.0f;
                L.btnDrawerCheckUpdate = D2D1::RectF(sx, btnY, sx + innerW, btnY + 38.0f);
            }
        }
    }
    g_layoutDirty = false;
}

HitId HitTestClient(float x, float y, int& outDropdownIdx) {
    outDropdownIdx = -1;
    if (g_layoutDirty) ComputeLayout();
    const LayoutRects& L = g_layout;

    // window controls always active
    if (PtInRectF(L.btnClose, x, y)) return HitId::BtnClose;
    if (PtInRectF(L.btnMax, x, y)) return HitId::BtnMax;
    if (PtInRectF(L.btnMin, x, y)) return HitId::BtnMin;

    // ignore main UI clicks until UI has started fading in
    if (g_bootPhase != BootPhase::UiFadeIn && g_bootPhase != BootPhase::Ready) {
        return HitId::None;
    }

    if (PtInRectF(L.btnDownloads, x, y)) return HitId::BtnDownloads;
    if (PtInRectF(L.btnFriends, x, y)) return HitId::BtnFriends;
    if (PtInRectF(L.btnSettings, x, y)) return HitId::BtnSettings;

    if (g_settingsOpen && g_drawerProgress > 0.5f) {
        if (g_drawerMode == DrawerMode::Settings && g_openDropdown != OpenDropdown::None) {
            for (size_t i = 0; i < L.dropdownItems.size(); ++i) {
                if (PtInRectF(L.dropdownItems[i], x, y)) {
                    outDropdownIdx = static_cast<int>(i);
                    return HitId::DropdownItemBase;
                }
            }
        }
        if (PtInRectF(L.drawer, x, y)) {
            if (g_drawerMode != DrawerMode::Friends && PtInRectF(L.settingsBack, x, y)) return HitId::SettingsBack;
            if (g_drawerMode == DrawerMode::Settings) {
                if (PtInRectF(L.dropLanguage, x, y)) return HitId::DropLanguage;
                if (PtInRectF(L.dropRegion, x, y)) return HitId::DropRegion;
                if (PtInRectF(L.musicSliderHit, x, y)) return HitId::MusicSlider;
                if (PtInRectF(L.chkHide, x, y)) return HitId::ChkHide;
                if (PtInRectF(L.linkOpenDir, x, y)) return HitId::LinkOpenDir;
                if (PtInRectF(L.linkOpenAppData, x, y)) return HitId::LinkOpenAppData;
                if (PtInRectF(L.linkSyncData, x, y)) return HitId::LinkSyncData;
                if (PtInRectF(L.linkCheckUpdate, x, y)) return HitId::LinkCheckUpdate;
            } else if (g_drawerMode == DrawerMode::Friends) {
                if (PtInRectF(L.friendsTabs[0], x, y)) return HitId::FriendsTabList;
                if (PtInRectF(L.friendsTabs[1], x, y)) return HitId::FriendsTabAdd;
                if (PtInRectF(L.friendsTabs[2], x, y)) return HitId::FriendsTabSettings;
            } else {
                if (PtInRectF(L.btnDrawerDownload, x, y)) return HitId::BtnDrawerDownload;
                if (PtInRectF(L.btnDrawerCheckUpdate, x, y)) return HitId::BtnDrawerCheckUpdate;
            }
            return HitId::None;
        }
        if (y >= 44.0f) return HitId::SettingsBackdrop;
        return HitId::None;
    }
    if (PtInRectF(L.btnLaunch, x, y)) return HitId::BtnLaunch;
    if (PtInRectF(L.btnLaunchGear, x, y)) return HitId::BtnLaunchGear;
    if (PtInRectF(L.btnDiscord, x, y)) return HitId::BtnDiscord;
    if (PtInRectF(L.btnSyncMini, x, y)) return HitId::BtnSyncMini;
    if (PtInRectF(L.serverRow, x, y)) return HitId::ServerRow;
    if (PtInRectF(L.statWins, x, y)) return HitId::StatWins;
    if (PtInRectF(L.statKills, x, y)) return HitId::StatKills;
    if (PtInRectF(L.statMatches, x, y)) return HitId::StatMatches;
    return HitId::None;
}

bool IsClickableHit(HitId id) {
    switch (id) {
        case HitId::BtnDownloads:
        case HitId::BtnFriends:
        case HitId::BtnSettings:
        case HitId::BtnMin:
        case HitId::BtnMax:
        case HitId::BtnClose:
        case HitId::ServerRow:
        case HitId::BtnLaunch:
        case HitId::BtnLaunchGear:
        case HitId::BtnDiscord:
        case HitId::BtnSyncMini:
        case HitId::SettingsBack:
        case HitId::DropLanguage:
        case HitId::DropRegion:
        case HitId::MusicSlider:
        case HitId::ChkHide:
        case HitId::LinkOpenDir:
        case HitId::LinkOpenAppData:
        case HitId::LinkSyncData:
        case HitId::LinkCheckUpdate:
        case HitId::BtnDrawerDownload:
        case HitId::BtnDrawerCheckUpdate:
        case HitId::FriendsTabList:
        case HitId::FriendsTabAdd:
        case HitId::FriendsTabSettings:
        case HitId::DropdownItemBase:
            return true;
        default:
            return false;
    }
}

// ---------------------------------------------------------------------------
// Direct2D Rendering
// ---------------------------------------------------------------------------
void PaintWindowControls(const LayoutRects& L) {
    if (g_hoverId == HitId::BtnMin) {
        g_brush->SetColor(HexColor(0xFFFFFF, 0.10f));
        g_rt->FillRectangle(L.btnMin, g_brush.Get());
    }
    g_brush->SetColor(HexColor(0xE0E0E0));
    g_rt->DrawLine(D2D1::Point2F(L.btnMin.left + 9.0f, 11.0f), D2D1::Point2F(L.btnMin.right - 9.0f, 11.0f), g_brush.Get(), 1.6f);

    if (g_hoverId == HitId::BtnMax) {
        g_brush->SetColor(HexColor(0xFFFFFF, 0.10f));
        g_rt->FillRectangle(L.btnMax, g_brush.Get());
    }
    g_brush->SetColor(HexColor(0xE0E0E0));
    g_rt->DrawRectangle(D2D1::RectF(L.btnMax.left + 9.5f, 6.5f, L.btnMax.right - 9.5f, 15.5f), g_brush.Get(), 1.3f);

    if (g_hoverId == HitId::BtnClose) {
        g_brush->SetColor(HexColor(0xC42B1C));
        g_rt->FillRectangle(L.btnClose, g_brush.Get());
    }
    g_brush->SetColor(HexColor(g_hoverId == HitId::BtnClose ? 0xFFFFFF : 0xE0E0E0));
    g_rt->DrawLine(D2D1::Point2F(L.btnClose.left + 10.0f, 7.0f), D2D1::Point2F(L.btnClose.right - 10.0f, 15.0f), g_brush.Get(), 1.6f);
    g_rt->DrawLine(D2D1::Point2F(L.btnClose.right - 10.0f, 7.0f), D2D1::Point2F(L.btnClose.left + 10.0f, 15.0f), g_brush.Get(), 1.6f);
}

void PaintBrandLogo(float opacity) {
    if (!g_bmpLogo || opacity <= 0.005f) return;
    D2D1_SIZE_U px = g_bmpLogo->GetPixelSize();
    if (px.width == 0 || px.height == 0) return;

    float dpiScale = (std::max)(1.0f, g_dpi / 96.0f);
    float targetW = px.width / dpiScale;
    float targetH = px.height / dpiScale;

    if (targetH < 28.0f && targetW < 240.0f) {
        float s = (std::min)(28.0f / targetH, 240.0f / targetW);
        targetW *= s;
        targetH *= s;
    }
    float lx = std::round(16.0f * dpiScale) / dpiScale;
    float ly = std::round(((44.0f - targetH) * 0.5f) * dpiScale) / dpiScale;
    float rw = std::round(targetW * dpiScale) / dpiScale;
    float rh = std::round(targetH * dpiScale) / dpiScale;
    g_rt->DrawBitmap(g_bmpLogo.Get(), D2D1::RectF(lx, ly, lx + rw, ly + rh), opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

void PaintLauncher(HWND hwnd) {
    if (!EnsureDeviceResources(hwnd)) return;

    if (g_layoutDirty) ComputeLayout();
    const LayoutRects& L = g_layout;
    const auto& S = GetUiStrings(g_settings.language);
    const float W = g_widthDip;
    const float H = g_heightDip;

    g_rt->BeginDraw();

    // -----------------------------------------------------------------------
    // Stage 0 & 1: Radar loading screen + Radar fade out
    // -----------------------------------------------------------------------
    if (g_bootPhase == BootPhase::Radar || g_bootPhase == BootPhase::RadarFadeOut) {
        g_rt->Clear(HexColor(0x1E1E1E));

        if (g_radarAlpha > 0.005f) {
            float cx = W * 0.5f;
            float apexY = H * 0.5f - 44.0f;

            // expanding & fading radar signal anchored at tower apex
            if (g_bootPhase == BootPhase::Radar) {
                float p = std::clamp(g_radarPulseT / 0.82f, 0.0f, 1.0f);
                float eased = EaseOutQuad(p);
                float radius = 7.5f + eased * 44.0f;
                float sigAlpha = (1.0f - p) * 0.78f * g_radarAlpha;
                if (sigAlpha > 0.005f) {
                    g_brush->SetColor(HexColor(0x3D566E, sigAlpha));
                    g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, apexY), radius, radius), g_brush.Get());
                }
            }

            // static #2C3E50 radar pylon triangle
            if (g_radarPylonGeo) {
                D2D1_MATRIX_3X2_F prev;
                g_rt->GetTransform(&prev);
                g_rt->SetTransform(D2D1::Matrix3x2F::Translation(cx, apexY) * prev);
                g_brush->SetColor(HexColor(0x2C3E50, g_radarAlpha));
                g_rt->FillGeometry(g_radarPylonGeo.Get(), g_brush.Get());
                g_rt->SetTransform(prev);
            }

            // SEARCHING caption
            DrawUiText(S.searching, static_cast<UINT32>(wcslen(S.searching)), g_fmtRadarText.Get(),
                       D2D1::RectF(cx - 160.0f, apexY + 86.0f, cx + 160.0f, apexY + 108.0f),
                       HexColor(0x9E9E9E, g_radarAlpha));

            // bottom bar (33.4% width, 3px tall, 4px from bottom)
            float barW = W * 0.334f;
            g_brush->SetColor(HexColor(0x6E6E6E, g_radarAlpha));
            g_rt->FillRectangle(D2D1::RectF((W - barW) * 0.5f, H - 7.0f, (W + barW) * 0.5f, H - 4.0f), g_brush.Get());
        }

        PaintBrandLogo(1.0f);
        PaintWindowControls(L);

        HRESULT hr = g_rt->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) DiscardDeviceResources();
        return;
    }

    // -----------------------------------------------------------------------
    // Stage 2, 3, 4: Background fade-in -> UI fade-in -> Ready
    // -----------------------------------------------------------------------
    g_rt->Clear(HexColor(0x1E1E1E));

    D2D1_RECT_F mainRect = D2D1::RectF(0, 44.0f, W, H);
    g_rt->PushAxisAlignedClip(mainRect, D2D1_ANTIALIAS_MODE_ALIASED);

    // dark backdrop under background artwork
    g_brush->SetColor(HexColor(0x1E1E1E));
    g_rt->FillRectangle(mainRect, g_brush.Get());

    if (g_bmpBg && g_bgAlpha > 0.005f) {
        DrawBitmapCover(g_bmpBg.Get(), mainRect, g_bgAlpha);
    } else if (!g_bmpBg && g_bgAlpha > 0.005f) {
        g_brush->SetColor(HexColor(0x141720, g_bgAlpha));
        g_rt->FillRectangle(mainRect, g_brush.Get());
    }

    // main UI panel (hidden during BgFadeIn, smoothly fades in during UiFadeIn)
    if (g_uiAlpha > 0.005f) {
        bool pushedLayer = false;
        if (g_fadeLayer && g_uiAlpha < 0.999f) {
            D2D1_LAYER_PARAMETERS lp = D2D1::LayerParameters(
                mainRect, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                D2D1::IdentityMatrix(), g_uiAlpha);
            g_rt->PushLayer(lp, g_fadeLayer.Get());
            pushedLayer = true;
        }

        g_brush->SetColor(HexColor(0x0C0C10, 0.76f));
        g_rt->FillRectangle(L.leftPanel, g_brush.Get());

        const float padX = 38.0f;
        const float contentW = (L.leftPanel.right - L.leftPanel.left) - padX * 2.0f;
        float textTopY = L.serverRow.top - (32.0f + 14.0f + L.hDesc1 + 12.0f + L.hDesc2 + 12.0f + L.hDisc + 14.0f);

        DrawUiText(L"FORTWEB", 7, g_fmtTitle.Get(), D2D1::RectF(padX, textTopY, padX + contentW, textTopY + 34.0f), HexColor(0xFFFFFF));
        float ty = textTopY + 32.0f + 14.0f;

        DrawUiText(S.desc1, static_cast<UINT32>(wcslen(S.desc1)), g_fmtBody.Get(), D2D1::RectF(padX, ty, padX + contentW, ty + L.hDesc1 + 4.0f), HexColor(0xB7BAC0));
        ty += L.hDesc1 + 12.0f;

        DrawUiText(S.desc2, static_cast<UINT32>(wcslen(S.desc2)), g_fmtBody.Get(), D2D1::RectF(padX, ty, padX + contentW, ty + L.hDesc2 + 4.0f), HexColor(0xB7BAC0));
        ty += L.hDesc2 + 12.0f;

        DrawUiText(S.disclaimer, static_cast<UINT32>(wcslen(S.disclaimer)), g_fmtSmall.Get(), D2D1::RectF(padX, ty, padX + contentW, ty + L.hDisc + 4.0f), HexColor(0x8F939B));

        // SERVERS: ONLINE / OFFLINE / CHECKING
        std::wstring srvLbl = S.servers;
        float srvLblW = MeasureSingleLineWidth(g_fmtSmallBold.Get(), srvLbl);
        DrawUiText(srvLbl.c_str(), static_cast<UINT32>(srvLbl.size()), g_fmtSmallBold.Get(), L.serverRow, HexColor(0xD6D8DC));

        const wchar_t* srvVal = !g_serverChecked ? S.checking : (g_serverOnline ? S.online : S.offline);
        uint32_t srvColor = !g_serverChecked ? 0x9E9E9E : (g_serverOnline ? 0x2ECC40 : 0xE54D42);
        DrawUiText(srvVal, static_cast<UINT32>(wcslen(srvVal)), g_fmtSmallBold.Get(),
                   D2D1::RectF(L.serverRow.left + srvLblW + 6.0f, L.serverRow.top, L.serverRow.right, L.serverRow.bottom), HexColor(srvColor));

        // Launch split button
        {
            bool running = g_clientRunning.load();
            uint32_t launchCol = running ? 0x5B7556 : (g_hoverId == HitId::BtnLaunch ? (g_mouseDown ? 0x7EB472 : 0x99CE8E) : 0x8CC280);
            uint32_t gearCol = (g_hoverId == HitId::BtnLaunchGear) ? 0x7FB574 : 0x71A866;

            D2D1_RECT_F fullLaunch = D2D1::RectF(L.btnLaunch.left, L.btnLaunch.top, L.btnLaunchGear.right, L.btnLaunch.bottom);
            g_brush->SetColor(HexColor(launchCol));
            g_rt->FillRoundedRectangle(D2D1::RoundedRect(fullLaunch, 3.0f, 3.0f), g_brush.Get());

            g_rt->PushAxisAlignedClip(L.btnLaunchGear, D2D1_ANTIALIAS_MODE_ALIASED);
            g_brush->SetColor(HexColor(gearCol));
            g_rt->FillRoundedRectangle(D2D1::RoundedRect(fullLaunch, 3.0f, 3.0f), g_brush.Get());
            g_rt->PopAxisAlignedClip();

            g_brush->SetColor(HexColor(0x000000, 0.14f));
            g_rt->DrawLine(D2D1::Point2F(L.btnLaunchGear.left, L.btnLaunch.top), D2D1::Point2F(L.btnLaunchGear.left, L.btnLaunch.bottom), g_brush.Get(), 1.0f);

            const wchar_t* launchTxt = running ? S.running : S.launch;
            DrawUiText(launchTxt, static_cast<UINT32>(wcslen(launchTxt)), g_fmtLaunch.Get(),
                       D2D1::RectF(L.btnLaunch.left, L.btnLaunch.top + 10.0f, L.btnLaunch.right, L.btnLaunch.top + 42.0f),
                       HexColor(running ? 0xD7E2D5 : 0xFFFFFF));

            DrawUiText(L"1.8.2", 5, g_fmtTinyBold.Get(),
                       D2D1::RectF(L.btnLaunch.left, L.btnLaunch.top + 41.0f, L.btnLaunch.right, L.btnLaunch.top + 57.0f),
                       HexColor(0xFFFFFF, 0.85f));

            DrawGearIcon((L.btnLaunchGear.left + L.btnLaunchGear.right) * 0.5f,
                         (L.btnLaunchGear.top + L.btnLaunchGear.bottom) * 0.5f, 7.5f, HexColor(0xFFFFFF));
        }

        // Discord button with authentic Discord Clyde SVG path geometry
        {
            bool hovered = (g_hoverId == HitId::BtnDiscord);
            D2D1_ROUNDED_RECT dr = D2D1::RoundedRect(L.btnDiscord, 3.0f, 3.0f);
            if (g_bmpDiscordBg) {
                g_rt->PushAxisAlignedClip(L.btnDiscord, D2D1_ANTIALIAS_MODE_ALIASED);
                DrawBitmapCover(g_bmpDiscordBg.Get(), L.btnDiscord);
                g_brush->SetColor(HexColor(0x0E1018, hovered ? 0.32f : 0.45f));
                g_rt->FillRectangle(L.btnDiscord, g_brush.Get());
                g_rt->PopAxisAlignedClip();
            } else {
                g_brush->SetColor(HexColor(hovered ? 0x5865F2 : 0x4752C4));
                g_rt->FillRoundedRectangle(dr, g_brush.Get());
            }
            g_brush->SetColor(HexColor(0xFFFFFF, hovered ? 0.28f : 0.12f));
            g_rt->DrawRoundedRectangle(dr, g_brush.Get(), 1.0f);

            std::wstring dTxt = S.discord;
            float tw = MeasureSingleLineWidth(g_fmtBtn.Get(), dTxt);
            float dcx = (L.btnDiscord.left + L.btnDiscord.right) * 0.5f;
            float dcy = (L.btnDiscord.top + L.btnDiscord.bottom) * 0.5f;
            float iconSize = 20.0f;
            float totalW = iconSize + 9.0f + tw;
            float startX = dcx - totalW * 0.5f;
            DrawDiscordClyde(startX + iconSize * 0.5f, dcy, iconSize, HexColor(0xFFFFFF));
            DrawUiText(dTxt.c_str(), static_cast<UINT32>(dTxt.size()), g_fmtBtn.Get(),
                       D2D1::RectF(startX + iconSize + 9.0f, L.btnDiscord.top, startX + iconSize + 9.0f + tw + 4.0f, L.btnDiscord.bottom),
                       HexColor(0xFFFFFF));
        }

        // Career card
        {
            g_brush->SetColor(HexColor(0xFFFFFF, 0.04f));
            g_rt->FillRectangle(L.profileCard, g_brush.Get());
            g_brush->SetColor(HexColor(0xFFFFFF, 0.08f));
            g_rt->DrawRectangle(L.profileCard, g_brush.Get(), 1.0f);

            DrawUiText(S.career, static_cast<UINT32>(wcslen(S.career)), g_fmtSmallBold.Get(),
                       D2D1::RectF(L.profileCard.left + 12.0f, L.profileCard.top + 8.0f, L.profileCard.right - 90.0f, L.profileCard.top + 24.0f), HexColor(0x9DA1A8));

            if (g_career.valid) {
                std::wstring pt = FormatPlaytime(g_career.seconds);
                if (!pt.empty()) {
                    float ptw = MeasureSingleLineWidth(g_fmtSmall.Get(), pt);
                    DrawUiText(pt.c_str(), static_cast<UINT32>(pt.size()), g_fmtSmall.Get(),
                               D2D1::RectF(L.btnSyncMini.left - ptw - 8.0f, L.profileCard.top + 8.0f, L.btnSyncMini.left - 4.0f, L.profileCard.top + 24.0f), HexColor(0x777B84));
                }
            }

            DrawRefreshIcon((L.btnSyncMini.left + L.btnSyncMini.right) * 0.5f,
                            (L.btnSyncMini.top + L.btnSyncMini.bottom) * 0.5f,
                            HexColor(g_hoverId == HitId::BtnSyncMini ? 0xFFFFFF : 0x888D96));

            auto drawStat = [&](const D2D1_RECT_F& r, const std::wstring& val, const wchar_t* lbl) {
                g_brush->SetColor(HexColor(0x000000, 0.30f));
                g_rt->FillRectangle(r, g_brush.Get());
                DrawUiText(val.c_str(), static_cast<UINT32>(val.size()), g_fmtStatVal.Get(),
                           D2D1::RectF(r.left, r.top + 5.0f, r.right, r.top + 25.0f), HexColor(0xFFFFFF));
                DrawUiText(lbl, static_cast<UINT32>(wcslen(lbl)), g_fmtStatLbl.Get(),
                           D2D1::RectF(r.left, r.top + 26.0f, r.right, r.bottom - 3.0f), HexColor(0x8D919A));
            };

            if (g_career.valid) {
                drawStat(L.statWins, std::to_wstring(g_career.wins), S.wins);
                drawStat(L.statKills, std::to_wstring(g_career.kills), S.kills);
                drawStat(L.statMatches, std::to_wstring(g_career.matches), S.matches);
                drawStat(L.statXp, FormatNumberCommas(g_career.xp), S.xp);
            } else {
                drawStat(L.statWins, L"—", S.wins);
                drawStat(L.statKills, L"—", S.kills);
                drawStat(L.statMatches, L"—", S.matches);
                drawStat(L.statXp, L"—", S.xp);
                DrawUiText(S.noStats, static_cast<UINT32>(wcslen(S.noStats)), g_fmtSmall.Get(),
                           D2D1::RectF(L.profileCard.left + 12.0f, L.statWins.bottom + 6.0f, L.profileCard.right - 12.0f, L.profileCard.bottom - 4.0f), HexColor(0x7C8089));
            }
        }

        if (!g_errorBannerMsg.empty() && L.errorBanner.bottom > L.errorBanner.top) {
            g_brush->SetColor(HexColor(0xE54D42, 0.20f));
            g_rt->FillRectangle(L.errorBanner, g_brush.Get());
            g_brush->SetColor(HexColor(0xE54D42));
            g_rt->FillRectangle(D2D1::RectF(L.errorBanner.left, L.errorBanner.top, L.errorBanner.left + 3.0f, L.errorBanner.bottom), g_brush.Get());
            DrawUiText(g_errorBannerMsg.c_str(), static_cast<UINT32>(g_errorBannerMsg.size()), g_fmtSmall.Get(),
                       D2D1::RectF(L.errorBanner.left + 10.0f, L.errorBanner.top + 8.0f, L.errorBanner.right - 8.0f, L.errorBanner.bottom - 4.0f), HexColor(0xFFB8B2));
        }

        if (pushedLayer) {
            g_rt->PopLayer();
        }
    }

    // Hover tooltip
    if (g_bootPhase == BootPhase::Ready && !g_settingsOpen) {
        std::wstring tip;
        if (g_hoverId == HitId::StatWins && g_career.valid) tip = g_career.tipWins;
        else if (g_hoverId == HitId::StatKills && g_career.valid) tip = g_career.tipKills;
        else if (g_hoverId == HitId::StatMatches && g_career.valid) tip = g_career.tipMatches;
        else if (g_hoverId == HitId::ServerRow && g_serverOnline && g_serverPingMs > 0) {
            tip = L"Ping: " + std::to_wstring(g_serverPingMs) + L"ms";
        }
        if (!tip.empty()) {
            float tw = MeasureSingleLineWidth(g_fmtSmall.Get(), tip) + 16.0f;
            float tx = std::clamp(g_mouseDip.x + 12.0f, 8.0f, W - tw - 8.0f);
            float tyTip = (std::max)(50.0f, g_mouseDip.y - 28.0f);
            D2D1_RECT_F tr = D2D1::RectF(tx, tyTip, tx + tw, tyTip + 24.0f);
            g_brush->SetColor(HexColor(0x16161A, 0.95f));
            g_rt->FillRoundedRectangle(D2D1::RoundedRect(tr, 2.0f, 2.0f), g_brush.Get());
            g_brush->SetColor(HexColor(0xFFFFFF, 0.16f));
            g_rt->DrawRoundedRectangle(D2D1::RoundedRect(tr, 2.0f, 2.0f), g_brush.Get(), 1.0f);
            DrawUiText(tip.c_str(), static_cast<UINT32>(tip.size()), g_fmtSmall.Get(),
                       D2D1::RectF(tr.left + 8.0f, tr.top + 4.0f, tr.right - 6.0f, tr.bottom), HexColor(0xE6E6E6));
        }
    }

    // Right slide-over drawer (Settings / Updates / Friends)
    if (g_drawerProgress > 0.005f) {
        g_brush->SetColor(HexColor(0x000000, 0.56f * g_drawerProgress));
        g_rt->FillRectangle(mainRect, g_brush.Get());

        if (g_drawerMode == DrawerMode::Friends) {
            // Pure black Friends panel matching img 2 1:1
            g_brush->SetColor(HexColor(0x000000));
            g_rt->FillRectangle(L.drawer, g_brush.Get());

            const HitId tabHits[3] = {HitId::FriendsTabList, HitId::FriendsTabAdd, HitId::FriendsTabSettings};
            for (int t = 0; t < 3; ++t) {
                const D2D1_RECT_F& tr = L.friendsTabs[t];
                bool isAct = (g_friendsTab == t);
                bool isHov = (g_hoverId == tabHits[t]);
                if (isHov) {
                    g_brush->SetColor(HexColor(0xFFFFFF, 0.06f));
                    g_rt->FillRectangle(tr, g_brush.Get());
                }
                float tcx = (tr.left + tr.right) * 0.5f;
                float tcy = (tr.top + tr.bottom) * 0.5f;
                if (t == 0) DrawFriendsTabAvatarIcon(tcx, tcy, isAct || isHov);
                else if (t == 1) DrawFriendsTabAddIcon(tcx, tcy, isAct || isHov);
                else DrawFriendsTabSettingsIcon(tcx, tcy, isAct || isHov);
            }

            g_brush->SetColor(HexColor(0x1E1E1E));
            float tabTop = L.friendsTabs[0].top;
            float tabBot = L.friendsTabs[0].bottom;
            g_rt->DrawLine(D2D1::Point2F(L.friendsTabs[0].right, tabTop), D2D1::Point2F(L.friendsTabs[0].right, tabBot), g_brush.Get(), 1.0f);
            g_rt->DrawLine(D2D1::Point2F(L.friendsTabs[1].right, tabTop), D2D1::Point2F(L.friendsTabs[1].right, tabBot), g_brush.Get(), 1.0f);
            g_rt->DrawLine(D2D1::Point2F(L.drawer.left, tabBot), D2D1::Point2F(L.drawer.right, tabBot), g_brush.Get(), 1.0f);
            g_rt->DrawLine(D2D1::Point2F(L.drawer.left, L.drawer.top), D2D1::Point2F(L.drawer.left, L.drawer.bottom), g_brush.Get(), 1.0f);
        } else {
        g_brush->SetColor(HexColor(0x2B2B2B));
        g_rt->FillRectangle(L.drawer, g_brush.Get());

        float hx = L.drawer.left;
        float hy = L.drawer.top;
        g_brush->SetColor(HexColor(0x383838));
        g_rt->DrawLine(D2D1::Point2F(hx, hy + 50.0f), D2D1::Point2F(L.drawer.right, hy + 50.0f), g_brush.Get(), 1.0f);

        g_brush->SetColor(HexColor(g_hoverId == HitId::SettingsBack ? 0xFFFFFF : 0x9E9E9E));
        float bcx = (L.settingsBack.left + L.settingsBack.right) * 0.5f;
        float bcy = (L.settingsBack.top + L.settingsBack.bottom) * 0.5f;
        g_rt->DrawLine(D2D1::Point2F(bcx + 3.0f, bcy - 5.5f), D2D1::Point2F(bcx - 2.5f, bcy), g_brush.Get(), 1.6f);
        g_rt->DrawLine(D2D1::Point2F(bcx - 2.5f, bcy), D2D1::Point2F(bcx + 3.0f, bcy + 5.5f), g_brush.Get(), 1.6f);

        const wchar_t* drawerTitle = (g_drawerMode == DrawerMode::Updates) ? S.updatesTitle : S.settings;
        DrawUiText(drawerTitle, static_cast<UINT32>(wcslen(drawerTitle)), g_fmtSettingsHead.Get(),
                   D2D1::RectF(hx + 56.0f, hy, L.drawer.right - 16.0f, hy + 50.0f), HexColor(0x9E9E9E));

        if (g_drawerMode == DrawerMode::Settings) {
        float sx = L.dropLanguage.left;

        // LANGUAGE dropdown + EXPERIMENTAL badge
        DrawUiText(S.language, static_cast<UINT32>(wcslen(S.language)), g_fmtSmall.Get(),
                   D2D1::RectF(sx, L.dropLanguage.top - 16.0f, L.drawer.right - 20.0f, L.dropLanguage.top - 1.0f), HexColor(0x9E9E9E));

        g_brush->SetColor(HexColor(g_hoverId == HitId::DropLanguage || g_openDropdown == OpenDropdown::Language ? 0x7F7F7F : 0x737373));
        g_rt->FillRectangle(L.dropLanguage, g_brush.Get());
        const wchar_t* curLang = GetLangDisplayName(g_settings.language);
        DrawUiText(curLang, static_cast<UINT32>(wcslen(curLang)), g_fmtSelect.Get(),
                   D2D1::RectF(L.dropLanguage.left + 14.0f, L.dropLanguage.top, L.dropLanguage.right - 28.0f, L.dropLanguage.bottom), HexColor(0xFFFFFF));
        DrawChevronDown(L.dropLanguage.right - 16.0f, (L.dropLanguage.top + L.dropLanguage.bottom) * 0.5f, 4.5f, HexColor(0xE0E0E0));

        std::wstring expTxt = S.experimental;
        float expW = MeasureSingleLineWidth(g_fmtTinyBold.Get(), expTxt) + 14.0f;
        D2D1_RECT_F expRect = D2D1::RectF(sx, L.dropLanguage.bottom + 6.0f, sx + expW, L.dropLanguage.bottom + 24.0f);
        g_brush->SetColor(HexColor(0xF0B94A, 0.14f));
        g_rt->FillRectangle(expRect, g_brush.Get());
        g_brush->SetColor(HexColor(0xF0B94A, 0.38f));
        g_rt->DrawRectangle(expRect, g_brush.Get(), 1.0f);
        DrawUiText(expTxt.c_str(), static_cast<UINT32>(expTxt.size()), g_fmtTinyBold.Get(), expRect, HexColor(0xF0B94A));

        // MATCHMAKING REGION dropdown
        DrawUiText(S.region, static_cast<UINT32>(wcslen(S.region)), g_fmtSmall.Get(),
                   D2D1::RectF(sx, L.dropRegion.top - 16.0f, L.drawer.right - 20.0f, L.dropRegion.top - 1.0f), HexColor(0x9E9E9E));

        g_brush->SetColor(HexColor(g_hoverId == HitId::DropRegion || g_openDropdown == OpenDropdown::Region ? 0x7F7F7F : 0x737373));
        g_rt->FillRectangle(L.dropRegion, g_brush.Get());
        std::wstring curReg = GetRegionDisplayName(g_career.region);
        DrawUiText(curReg.c_str(), static_cast<UINT32>(curReg.size()), g_fmtSelect.Get(),
                   D2D1::RectF(L.dropRegion.left + 14.0f, L.dropRegion.top, L.dropRegion.right - 28.0f, L.dropRegion.bottom), HexColor(0xFFFFFF));
        DrawChevronDown(L.dropRegion.right - 16.0f, (L.dropRegion.top + L.dropRegion.bottom) * 0.5f, 4.5f, HexColor(0xE0E0E0));

        if (!g_prefsStatusMsg.empty()) {
            DrawUiText(g_prefsStatusMsg.c_str(), static_cast<UINT32>(g_prefsStatusMsg.size()), g_fmtSmall.Get(),
                       D2D1::RectF(sx, L.dropRegion.bottom + 3.0f, L.drawer.right - 20.0f, L.dropRegion.bottom + 18.0f), HexColor(0x8CC280));
        }

        // LAUNCHER MUSIC slider
        int volPct = static_cast<int>(std::lround(g_settings.musicVolume * 100.0f));
        std::wstring pctStr = std::to_wstring(volPct) + L"%";
        float pctW = MeasureSingleLineWidth(g_fmtSmallBold.Get(), pctStr);

        DrawUiText(S.music, static_cast<UINT32>(wcslen(S.music)), g_fmtSmall.Get(),
                   D2D1::RectF(sx, L.musicSliderTrack.top - 22.0f, L.musicSliderTrack.right - pctW - 8.0f, L.musicSliderTrack.top - 6.0f), HexColor(0x9E9E9E));
        DrawUiText(pctStr.c_str(), static_cast<UINT32>(pctStr.size()), g_fmtSmallBold.Get(),
                   D2D1::RectF(L.musicSliderTrack.right - pctW - 2.0f, L.musicSliderTrack.top - 22.0f, L.musicSliderTrack.right + 4.0f, L.musicSliderTrack.top - 6.0f), HexColor(0xE6E6E6));

        g_brush->SetColor(HexColor(0x4E4E4E));
        g_rt->FillRectangle(L.musicSliderTrack, g_brush.Get());
        float fillX = L.musicSliderTrack.left + (L.musicSliderTrack.right - L.musicSliderTrack.left) * g_settings.musicVolume;
        g_brush->SetColor(HexColor(0x8CC280));
        g_rt->FillRectangle(D2D1::RectF(L.musicSliderTrack.left, L.musicSliderTrack.top, fillX, L.musicSliderTrack.bottom), g_brush.Get());

        bool knobHot = (g_hoverId == HitId::MusicSlider || g_draggingMusicSlider);
        D2D1_RECT_F knob = D2D1::RectF(fillX - 5.5f, L.musicSliderTrack.top - 5.0f, fillX + 5.5f, L.musicSliderTrack.bottom + 5.0f);
        g_brush->SetColor(HexColor(knobHot ? 0xA8DF9D : 0x8CC280));
        g_rt->FillRectangle(knob, g_brush.Get());

        // Hide After Launch checkbox
        D2D1_RECT_F box = D2D1::RectF(L.chkHide.left, L.chkHide.top + 2.0f, L.chkHide.left + 17.0f, L.chkHide.top + 19.0f);
        if (g_settings.hideAfterLaunch) {
            g_brush->SetColor(HexColor(0x8CC280));
            g_rt->FillRectangle(box, g_brush.Get());
            g_brush->SetColor(HexColor(0x1A1A1A));
            g_rt->DrawLine(D2D1::Point2F(box.left + 3.5f, box.top + 8.5f), D2D1::Point2F(box.left + 7.0f, box.top + 12.5f), g_brush.Get(), 2.0f);
            g_rt->DrawLine(D2D1::Point2F(box.left + 7.0f, box.top + 12.5f), D2D1::Point2F(box.left + 13.5f, box.top + 4.5f), g_brush.Get(), 2.0f);
        } else {
            g_brush->SetColor(HexColor(0xD0D0D0));
            g_rt->DrawRectangle(box, g_brush.Get(), 1.7f);
        }
        DrawUiText(S.hideAfterLaunch, static_cast<UINT32>(wcslen(S.hideAfterLaunch)), g_fmtLink.Get(),
                   D2D1::RectF(box.right + 13.0f, L.chkHide.top, L.chkHide.right, L.chkHide.bottom), HexColor(0xDCDCDC));

        float divY = L.chkHide.bottom + 10.0f;
        g_brush->SetColor(HexColor(0x3F3F3F));
        g_rt->DrawLine(D2D1::Point2F(sx, divY), D2D1::Point2F(L.drawer.right - 28.0f, divY), g_brush.Get(), 1.0f);

        auto drawLink = [&](const D2D1_RECT_F& r, const wchar_t* label, HitId id) {
            bool hov = (g_hoverId == id);
            DrawUiText(label, static_cast<UINT32>(wcslen(label)), g_fmtLink.Get(), r, HexColor(hov ? 0xFFFFFF : 0xD4D4D4));
            if (hov) {
                float lw = MeasureSingleLineWidth(g_fmtLink.Get(), label);
                g_brush->SetColor(HexColor(0xFFFFFF));
                g_rt->DrawLine(D2D1::Point2F(r.left, r.bottom - 2.0f), D2D1::Point2F(r.left + lw, r.bottom - 2.0f), g_brush.Get(), 1.0f);
            }
        };
        drawLink(L.linkOpenDir, S.openDir, HitId::LinkOpenDir);
        drawLink(L.linkOpenAppData, S.openAppData, HitId::LinkOpenAppData);
        drawLink(L.linkSyncData, S.syncData, HitId::LinkSyncData);
        drawLink(L.linkCheckUpdate, S.checkUpdate, HitId::LinkCheckUpdate);

        if (!g_updateSettingsMsg.empty()) {
            DrawUiText(g_updateSettingsMsg.c_str(), static_cast<UINT32>(g_updateSettingsMsg.size()), g_fmtSmall.Get(),
                       D2D1::RectF(sx, L.linkCheckUpdate.bottom + 4.0f, L.drawer.right - 20.0f, L.linkCheckUpdate.bottom + 22.0f), HexColor(0x9E9E9E));
        }

        std::wstring verLine = std::wstring(L"FortWeb Launcher ") + APP_VERSION_WIDE;
        DrawUiText(verLine.c_str(), static_cast<UINT32>(verLine.size()), g_fmtFooter.Get(),
                   D2D1::RectF(L.drawer.left, H - 48.0f, L.drawer.right, H - 29.0f), HexColor(0xDCDCDC));
        DrawUiText(L"fortwebgame.net", 15, g_fmtFooter.Get(),
                   D2D1::RectF(L.drawer.left, H - 29.0f, L.drawer.right, H - 12.0f), HexColor(0x8E8E8E));

        if (g_openDropdown != OpenDropdown::None && !L.dropdownItems.empty()) {
            g_brush->SetColor(HexColor(0x363636));
            g_rt->FillRectangle(L.dropdownMenu, g_brush.Get());

            for (size_t i = 0; i < L.dropdownItems.size(); ++i) {
                const D2D1_RECT_F& ir = L.dropdownItems[i];
                bool isSel = (g_openDropdown == OpenDropdown::Language)
                    ? (g_settings.language == kLangOptions[i].code)
                    : (g_career.region == kRegionOptions[i].code);
                bool isHov = (g_hoverId == HitId::DropdownItemBase && g_hoverDropdownIdx == static_cast<int>(i));

                if (isHov) {
                    g_brush->SetColor(HexColor(0x4E4E4E));
                    g_rt->FillRectangle(ir, g_brush.Get());
                } else if (isSel) {
                    g_brush->SetColor(HexColor(0x424242));
                    g_rt->FillRectangle(ir, g_brush.Get());
                }
                if (isSel) {
                    g_brush->SetColor(HexColor(0x8CC280));
                    g_rt->FillRectangle(D2D1::RectF(ir.left, ir.top, ir.left + 3.0f, ir.bottom), g_brush.Get());
                }

                const wchar_t* itemTxt = (g_openDropdown == OpenDropdown::Language)
                    ? kLangOptions[i].label
                    : kRegionOptions[i].label;
                DrawUiText(itemTxt, static_cast<UINT32>(wcslen(itemTxt)), g_fmtLink.Get(),
                           D2D1::RectF(ir.left + 14.0f, ir.top, ir.right - 8.0f, ir.bottom), HexColor(0xFFFFFF));
            }

            g_brush->SetColor(HexColor(0x555555));
            g_rt->DrawRectangle(L.dropdownMenu, g_brush.Get(), 1.0f);
        }
        } else {
            // Updates drawer content
            float sx = hx + 28.0f;
            float innerW = (L.drawer.right - L.drawer.left) - 56.0f;
            float sy = hy + 50.0f + 22.0f;
            bool hasUpdate = (g_updateUiState == "available" || g_updateUiState == "downloading");

            // Current version header + status pill
            DrawUiText(S.currentVersion, static_cast<UINT32>(wcslen(S.currentVersion)), g_fmtSmall.Get(),
                       D2D1::RectF(sx, sy, sx + innerW, sy + 16.0f), HexColor(0x9E9E9E));

            std::wstring curVer = std::wstring(L"v") + APP_VERSION_WIDE;
            DrawUiText(curVer.c_str(), static_cast<UINT32>(curVer.size()), g_fmtSelect.Get(),
                       D2D1::RectF(sx, sy + 18.0f, sx + 120.0f, sy + 42.0f), HexColor(0xFFFFFF));

            if (g_updateUiState == "up_to_date") {
                float bw = MeasureSingleLineWidth(g_fmtTinyBold.Get(), S.upToDateBadge) + 14.0f;
                D2D1_RECT_F badge = D2D1::RectF(sx + innerW - bw, sy + 20.0f, sx + innerW, sy + 39.0f);
                g_brush->SetColor(HexColor(0x8CC280, 0.16f));
                g_rt->FillRectangle(badge, g_brush.Get());
                g_brush->SetColor(HexColor(0x8CC280, 0.42f));
                g_rt->DrawRectangle(badge, g_brush.Get(), 1.0f);
                DrawUiText(S.upToDateBadge, static_cast<UINT32>(wcslen(S.upToDateBadge)), g_fmtTinyBold.Get(), badge, HexColor(0x8CC280));
            } else if (hasUpdate) {
                std::wstring badgeTxt = L"v" + g_updateLatestVer;
                float bw = MeasureSingleLineWidth(g_fmtTinyBold.Get(), badgeTxt) + 16.0f;
                D2D1_RECT_F badge = D2D1::RectF(sx + innerW - bw, sy + 20.0f, sx + innerW, sy + 39.0f);
                g_brush->SetColor(HexColor(0xE54D42, 0.20f));
                g_rt->FillRectangle(badge, g_brush.Get());
                g_brush->SetColor(HexColor(0xE54D42, 0.55f));
                g_rt->DrawRectangle(badge, g_brush.Get(), 1.0f);
                DrawUiText(badgeTxt.c_str(), static_cast<UINT32>(badgeTxt.size()), g_fmtTinyBold.Get(), badge, HexColor(0xFF8A80));
            }

            float divY = sy + 52.0f;
            g_brush->SetColor(HexColor(0x3F3F3F));
            g_rt->DrawLine(D2D1::Point2F(sx, divY), D2D1::Point2F(sx + innerW, divY), g_brush.Get(), 1.0f);

            if (hasUpdate) {
                float ny = divY + 14.0f;
                DrawUiText(S.newVersion, static_cast<UINT32>(wcslen(S.newVersion)), g_fmtSmall.Get(),
                           D2D1::RectF(sx, ny, sx + innerW, ny + 16.0f), HexColor(0x9E9E9E));

                std::wstring newHeader = L"v" + g_updateLatestVer;
                std::wstring szStr = FormatFileSize(g_updateAssetSize);
                if (!szStr.empty()) newHeader += L"  •  " + szStr;
                DrawUiText(newHeader.c_str(), static_cast<UINT32>(newHeader.size()), g_fmtSelect.Get(),
                           D2D1::RectF(sx, ny + 18.0f, sx + innerW, ny + 44.0f), HexColor(0x8CC280));

                // What's New label + inset scrollable changelog card
                DrawUiText(S.whatsNew, static_cast<UINT32>(wcslen(S.whatsNew)), g_fmtSmall.Get(),
                           D2D1::RectF(sx, L.notesBox.top - 18.0f, sx + innerW, L.notesBox.top - 2.0f), HexColor(0x9E9E9E));

                g_brush->SetColor(HexColor(0x212124));
                g_rt->FillRectangle(L.notesBox, g_brush.Get());
                g_brush->SetColor(HexColor(0x3A3A40));
                g_rt->DrawRectangle(L.notesBox, g_brush.Get(), 1.0f);

                std::wstring notesDisplay = g_updateNotes.empty() ? std::wstring(S.noReleaseNotes) : g_updateNotes;
                if (!g_updateTitle.empty() && g_updateTitle != (L"FortWeb Launcher v" + g_updateLatestVer) && g_updateTitle != (L"v" + g_updateLatestVer)) {
                    notesDisplay = g_updateTitle + L"\n\n" + notesDisplay;
                }

                float notePad = 12.0f;
                float noteW = (L.notesBox.right - L.notesBox.left) - notePad * 2.0f;
                float noteViewH = (L.notesBox.bottom - L.notesBox.top) - notePad * 2.0f;
                float totalNotesH = MeasureWrappedTextHeight(g_fmtBody.Get(), notesDisplay.c_str(), noteW);
                g_notesMaxScroll = (std::max)(0.0f, totalNotesH - noteViewH);
                g_notesScrollY = std::clamp(g_notesScrollY, 0.0f, g_notesMaxScroll);

                D2D1_RECT_F notesClip = D2D1::RectF(L.notesBox.left + 1.0f, L.notesBox.top + 1.0f, L.notesBox.right - 1.0f, L.notesBox.bottom - 1.0f);
                g_rt->PushAxisAlignedClip(notesClip, D2D1_ANTIALIAS_MODE_ALIASED);
                DrawUiText(notesDisplay.c_str(), static_cast<UINT32>(notesDisplay.size()), g_fmtBody.Get(),
                           D2D1::RectF(L.notesBox.left + notePad, L.notesBox.top + notePad - g_notesScrollY,
                                       L.notesBox.right - notePad, L.notesBox.top + notePad - g_notesScrollY + totalNotesH + 16.0f),
                           HexColor(g_updateNotes.empty() ? 0x8E929B : 0xD8DCE2));
                g_rt->PopAxisAlignedClip();

                // subtle scroll indicator if notes overflow
                if (g_notesMaxScroll > 1.0f) {
                    float trackH = (L.notesBox.bottom - L.notesBox.top) - 8.0f;
                    float thumbH = (std::max)(22.0f, trackH * (noteViewH / totalNotesH));
                    float thumbY = L.notesBox.top + 4.0f + (trackH - thumbH) * (g_notesScrollY / g_notesMaxScroll);
                    g_brush->SetColor(HexColor(0xFFFFFF, 0.22f));
                    g_rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(L.notesBox.right - 5.0f, thumbY, L.notesBox.right - 2.0f, thumbY + thumbH), 1.5f, 1.5f), g_brush.Get());
                }

                // Download Update button
                bool dl = (g_updateUiState == "downloading");
                uint32_t btnCol = dl ? 0x5B7556 : (g_hoverId == HitId::BtnDrawerDownload ? (g_mouseDown ? 0x7EB472 : 0x99CE8E) : 0x8CC280);
                g_brush->SetColor(HexColor(btnCol));
                g_rt->FillRoundedRectangle(D2D1::RoundedRect(L.btnDrawerDownload, 3.0f, 3.0f), g_brush.Get());

                std::wstring btnLabel = dl
                    ? (std::wstring(S.downloadingPrefix) + std::to_wstring(g_updateProgress) + L"%")
                    : std::wstring(S.downloadUpdate);
                DrawUiText(btnLabel.c_str(), static_cast<UINT32>(btnLabel.size()), g_fmtBtn.Get(),
                           L.btnDrawerDownload, HexColor(dl ? 0xD7E2D5 : 0xFFFFFF));

                if (dl && L.drawerProgressTrack.right > L.drawerProgressTrack.left) {
                    g_brush->SetColor(HexColor(0x3E3E3E));
                    g_rt->FillRectangle(L.drawerProgressTrack, g_brush.Get());
                    float pw = (L.drawerProgressTrack.right - L.drawerProgressTrack.left) * (std::clamp(g_updateProgress, 0, 100) / 100.0f);
                    g_brush->SetColor(HexColor(0x8CC280));
                    g_rt->FillRectangle(D2D1::RectF(L.drawerProgressTrack.left, L.drawerProgressTrack.top, L.drawerProgressTrack.left + pw, L.drawerProgressTrack.bottom), g_brush.Get());
                } else if (L.btnDrawerCheckUpdate.bottom > L.btnDrawerCheckUpdate.top) {
                    bool hov = (g_hoverId == HitId::BtnDrawerCheckUpdate);
                    DrawUiText(S.checkUpdate, static_cast<UINT32>(wcslen(S.checkUpdate)), g_fmtSmall.Get(),
                               L.btnDrawerCheckUpdate, HexColor(hov ? 0xFFFFFF : 0x9E9E9E));
                }
            } else {
                // Up to date / Checking / Error box
                D2D1_RECT_F statusBox = D2D1::RectF(sx, divY + 18.0f, sx + innerW, divY + 62.0f);
                g_brush->SetColor(HexColor(0x212124));
                g_rt->FillRectangle(statusBox, g_brush.Get());
                g_brush->SetColor(HexColor(0x3A3A40));
                g_rt->DrawRectangle(statusBox, g_brush.Get(), 1.0f);

                std::wstring statusTxt = g_updateSettingsMsg;
                if (statusTxt.empty()) {
                    statusTxt = g_updateChecking.load() ? std::wstring(S.checkingUpdate) : std::wstring(S.upToDate);
                }
                uint32_t stCol = (g_updateUiState == "error") ? 0xFF8A80 : (g_updateUiState == "up_to_date" ? 0x8CC280 : 0xDCDCDC);
                DrawUiText(statusTxt.c_str(), static_cast<UINT32>(statusTxt.size()), g_fmtBody.Get(),
                           D2D1::RectF(statusBox.left + 12.0f, statusBox.top + 12.0f, statusBox.right - 12.0f, statusBox.bottom - 8.0f),
                           HexColor(stCol));

                bool busy = g_updateChecking.load();
                uint32_t cCol = busy ? 0x4A4A4A : (g_hoverId == HitId::BtnDrawerCheckUpdate ? 0x6A6A6A : 0x585858);
                g_brush->SetColor(HexColor(cCol));
                g_rt->FillRoundedRectangle(D2D1::RoundedRect(L.btnDrawerCheckUpdate, 2.0f, 2.0f), g_brush.Get());
                DrawUiText(busy ? S.checkingUpdate : S.checkUpdate,
                           static_cast<UINT32>(wcslen(busy ? S.checkingUpdate : S.checkUpdate)),
                           g_fmtBtn.Get(), L.btnDrawerCheckUpdate, HexColor(busy ? 0xA0A0A0 : 0xFFFFFF));
            }

            std::wstring verLine = std::wstring(L"FortWeb Launcher ") + APP_VERSION_WIDE;
            DrawUiText(verLine.c_str(), static_cast<UINT32>(verLine.size()), g_fmtFooter.Get(),
                       D2D1::RectF(L.drawer.left, H - 48.0f, L.drawer.right, H - 29.0f), HexColor(0xDCDCDC));
            DrawUiText(L"fortwebgame.net", 15, g_fmtFooter.Get(),
                       D2D1::RectF(L.drawer.left, H - 29.0f, L.drawer.right, H - 12.0f), HexColor(0x8E8E8E));
        }
        }
    }

    g_rt->PopAxisAlignedClip();

    // 4) Top bar
    g_brush->SetColor(HexColor(0x1E1E1E));
    g_rt->FillRectangle(L.topbar, g_brush.Get());

    PaintBrandLogo(1.0f);

    if (g_uiAlpha > 0.005f) {
        bool pushedTopLayer = false;
        D2D1_RECT_F toolsClip = D2D1::RectF(W * 0.4f, 0, L.btnMin.left, 24.0f);
        if (g_fadeLayer && g_uiAlpha < 0.999f) {
            D2D1_LAYER_PARAMETERS lp = D2D1::LayerParameters(
                toolsClip, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                D2D1::IdentityMatrix(), g_uiAlpha);
            g_rt->PushLayer(lp, g_fadeLayer.Get());
            pushedTopLayer = true;
        }

        D2D1_RECT_F pill = D2D1::RectF(L.btnSettings.left - 68.0f, 0, L.btnSettings.right, 22.0f);
        g_brush->SetColor(HexColor(0x343434));
        g_rt->FillRectangle(pill, g_brush.Get());

        std::wstring accName = g_career.who.empty() ? g_winUser : g_career.who;
        float accW = MeasureSingleLineWidth(g_fmtAccount.Get(), accName);
        float accRight = pill.left - 14.0f;
        float accLeft = accRight - accW - 28.0f;
        DrawUserOnlineIcon(accLeft, 11.0f);
        DrawUiText(accName.c_str(), static_cast<UINT32>(accName.size()), g_fmtAccount.Get(),
                   D2D1::RectF(accLeft + 16.0f, 0, accRight - 10.0f, 22.0f), HexColor(0x828282));
        DrawChevronDown(accRight - 4.0f, 11.0f, 3.0f, HexColor(0x666666));

        float dlCx = pill.left + 17.0f;
        float frCx = pill.left + 51.0f;
        float stCx = (L.btnSettings.left + L.btnSettings.right) * 0.5f;

        bool updatesActive = (g_settingsOpen && g_drawerMode == DrawerMode::Updates);
        bool settingsActive = (g_settingsOpen && g_drawerMode == DrawerMode::Settings);
        bool hasNewUpdate = (g_updateUiState == "available" || g_updateUiState == "downloading");

        if (g_hoverId == HitId::BtnDownloads || updatesActive) {
            g_brush->SetColor(HexColor(0xFFFFFF, updatesActive ? 0.12f : 0.08f));
            g_rt->FillRectangle(L.btnDownloads, g_brush.Get());
        }
        if (g_bmpIconDl) g_rt->DrawBitmap(g_bmpIconDl.Get(), D2D1::RectF(dlCx - 6.5f, 4.5f, dlCx + 6.5f, 17.5f));
        else DrawDownloadIcon(dlCx, 11.0f, HexColor((updatesActive || g_hoverId == HitId::BtnDownloads || hasNewUpdate) ? 0xFFFFFF : 0x969696));

        if (hasNewUpdate) {
            DrawUpdateBadge(L.btnDownloads.right - 7.5f, 6.5f);
        }

        bool friendsActive = (g_settingsOpen && g_drawerMode == DrawerMode::Friends);
        if (g_hoverId == HitId::BtnFriends || friendsActive) {
            g_brush->SetColor(HexColor(0xFFFFFF, friendsActive ? 0.12f : 0.08f));
            g_rt->FillRectangle(L.btnFriends, g_brush.Get());
        }
        if (g_bmpIconFriends) g_rt->DrawBitmap(g_bmpIconFriends.Get(), D2D1::RectF(frCx - 6.5f, 4.5f, frCx + 6.5f, 17.5f));
        else DrawFriendsIcon(frCx, 11.0f, HexColor((friendsActive || g_hoverId == HitId::BtnFriends) ? 0xFFFFFF : 0x969696));

        if (g_hoverId == HitId::BtnSettings || settingsActive) {
            g_brush->SetColor(HexColor(0xFFFFFF, settingsActive ? 0.12f : 0.08f));
            g_rt->FillRectangle(L.btnSettings, g_brush.Get());
        }
        if (g_bmpIconSettings) g_rt->DrawBitmap(g_bmpIconSettings.Get(), D2D1::RectF(stCx - 6.5f, 4.5f, stCx + 6.5f, 17.5f));
        else DrawGearIcon(stCx, 11.0f, 5.4f, HexColor((settingsActive || g_hoverId == HitId::BtnSettings) ? 0xFFFFFF : 0x969696));

        if (pushedTopLayer) {
            g_rt->PopLayer();
        }
    }

    PaintWindowControls(L);

    HRESULT hr = g_rt->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        DiscardDeviceResources();
        RequestRepaint(true);
    }
}

void SetDrawerOpen(bool open, DrawerMode mode = DrawerMode::Settings) {
    g_settingsOpen = open;
    if (open) {
        if (g_drawerMode != mode) {
            g_openDropdown = OpenDropdown::None;
            g_notesScrollY = 0.0f;
        }
        g_drawerMode = mode;
    } else {
        g_openDropdown = OpenDropdown::None;
        g_prefsStatusMsg.clear();
    }
    g_lastFrameTime = std::chrono::steady_clock::now();
    RequestRepaint(true);
}

void HandleClick(HWND hwnd, HitId id, int dropIdx) {
    if (g_openDropdown != OpenDropdown::None &&
        id != HitId::DropdownItemBase &&
        id != HitId::DropLanguage &&
        id != HitId::DropRegion) {
        g_openDropdown = OpenDropdown::None;
        RequestRepaint(true);
        if (id == HitId::SettingsBackdrop) return;
    }

    switch (id) {
        case HitId::BtnMin:
            ShowWindow(hwnd, SW_MINIMIZE);
            break;
        case HitId::BtnMax:
            ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
            break;
        case HitId::BtnClose:
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            break;
        case HitId::BtnDownloads:
            if (g_settingsOpen && g_drawerMode == DrawerMode::Updates) {
                SetDrawerOpen(false);
            } else {
                SetDrawerOpen(true, DrawerMode::Updates);
                if (g_updateUiState != "available" && g_updateUiState != "downloading") {
                    CheckForUpdatesAsync(true);
                }
            }
            break;
        case HitId::BtnFriends:
            if (g_settingsOpen && g_drawerMode == DrawerMode::Friends) {
                SetDrawerOpen(false);
            } else {
                SetDrawerOpen(true, DrawerMode::Friends);
            }
            break;
        case HitId::FriendsTabList:
            g_friendsTab = 0;
            RequestRepaint(false);
            break;
        case HitId::FriendsTabAdd:
            g_friendsTab = 1;
            RequestRepaint(false);
            break;
        case HitId::FriendsTabSettings:
            g_friendsTab = 2;
            RequestRepaint(false);
            break;
        case HitId::BtnSettings:
            if (g_settingsOpen && g_drawerMode == DrawerMode::Settings) {
                SetDrawerOpen(false);
            } else {
                SetDrawerOpen(true, DrawerMode::Settings);
            }
            break;
        case HitId::BtnLaunchGear:
            SetDrawerOpen(true, DrawerMode::Settings);
            break;
        case HitId::SettingsBack:
        case HitId::SettingsBackdrop:
            SetDrawerOpen(false);
            break;
        case HitId::ServerRow:
            g_serverChecked = false;
            RequestRepaint(false);
            CheckServerStatusAsync();
            break;
        case HitId::BtnLaunch:
            LaunchGameClient();
            break;
        case HitId::BtnDiscord:
            ShellExecuteW(nullptr, L"open", L"https://discord.gg/7QQGQ27RwZ", nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case HitId::BtnDrawerDownload:
            if (g_updateUiState == "available") {
                StartUpdateDownloadAsync();
            }
            break;
        case HitId::BtnDrawerCheckUpdate:
            if (!g_updateChecking.load() && !g_updateDownloading.load()) {
                CheckForUpdatesAsync(true);
            }
            break;
        case HitId::BtnSyncMini:
        case HitId::LinkSyncData:
            if (!g_clientRunning.load()) {
                StopIdlePrewarmClient();
                SpawnStorageSyncAsync();
            } else {
                LoadCareerFromDisk();
                RequestRepaint(true);
            }
            break;
        case HitId::DropLanguage:
            g_openDropdown = (g_openDropdown == OpenDropdown::Language) ? OpenDropdown::None : OpenDropdown::Language;
            RequestRepaint(true);
            break;
        case HitId::DropRegion:
            g_openDropdown = (g_openDropdown == OpenDropdown::Region) ? OpenDropdown::None : OpenDropdown::Region;
            RequestRepaint(true);
            break;
        case HitId::DropdownItemBase:
            if (g_openDropdown == OpenDropdown::Language && dropIdx >= 0 && dropIdx < kLangOptionCount) {
                std::string prev = g_settings.language;
                g_settings.language = kLangOptions[dropIdx].code;
                SaveSettings(g_dataDir, g_settings);
                if (g_settings.language != prev) {
                    NotifyClientLanguageChanged();
                }
            } else if (g_openDropdown == OpenDropdown::Region && dropIdx >= 0 && dropIdx < kRegionOptionCount) {
                SaveRegionPreference(kRegionOptions[dropIdx].code);
            }
            g_openDropdown = OpenDropdown::None;
            RequestRepaint(true);
            break;
        case HitId::ChkHide:
            g_settings.hideAfterLaunch = !g_settings.hideAfterLaunch;
            SaveSettings(g_dataDir, g_settings);
            RequestRepaint(false);
            break;
        case HitId::LinkOpenDir:
            ShellExecuteW(nullptr, L"open", g_exeDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case HitId::LinkOpenAppData:
            ShellExecuteW(nullptr, L"open", g_dataDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case HitId::LinkCheckUpdate:
            SetDrawerOpen(true, DrawerMode::Updates);
            CheckForUpdatesAsync(true);
            break;
        default:
            break;
    }
}

void CloseLauncherCleanly(HWND hwnd) {
    if (g_launcherClosing) return;
    g_launcherClosing = true;

    ShowWindow(hwnd, SW_HIDE);

    KillTimer(hwnd, TIMER_PING);
    KillTimer(hwnd, TIMER_PREWARM);

    g_music.Stop(true);
    StopIdlePrewarmClient();
    DiscardDeviceResources();
    DestroyWindow(hwnd);
}

LRESULT CALLBACK LauncherWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_NCCALCSIZE: {
            if (wParam == TRUE) {
                if (IsZoomed(hwnd)) {
                    auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
                    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                    MONITORINFO mi{sizeof(mi)};
                    if (GetMonitorInfoW(mon, &mi)) {
                        params->rgrc[0] = mi.rcWork;
                    }
                }
                return 0;
            }
            break;
        }
        case WM_NCHITTEST: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd, &pt);
            RECT rc{};
            GetClientRect(hwnd, &rc);

            if (!IsZoomed(hwnd)) {
                const int border = static_cast<int>(6.0f * g_dpi / 96.0f);
                bool left = pt.x < border;
                bool right = pt.x >= rc.right - border;
                bool top = pt.y < border;
                bool bottom = pt.y >= rc.bottom - border;
                if (top && left) return HTTOPLEFT;
                if (top && right) return HTTOPRIGHT;
                if (bottom && left) return HTBOTTOMLEFT;
                if (bottom && right) return HTBOTTOMRIGHT;
                if (top) return HTTOP;
                if (bottom) return HTBOTTOM;
                if (left) return HTLEFT;
                if (right) return HTRIGHT;
            }

            float dx = pt.x * 96.0f / g_dpi;
            float dy = pt.y * 96.0f / g_dpi;
            if (dy < 44.0f) {
                int dummy = -1;
                HitId hit = HitTestClient(dx, dy, dummy);
                if (hit == HitId::None) {
                    return HTCAPTION;
                }
            }
            return HTCLIENT;
        }
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = static_cast<LONG>(900.0f * g_dpi / 96.0f);
            mmi->ptMinTrackSize.y = static_cast<LONG>(580.0f * g_dpi / 96.0f);
            return 0;
        }
        case WM_DPICHANGED: {
            g_dpi = static_cast<float>(HIWORD(wParam));
            if (g_rt) g_rt->SetDpi(g_dpi, g_dpi);
            DecodeAssetsAsync(g_dpi / 96.0f);
            auto* suggested = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            RequestRepaint(true);
            return 0;
        }
        case WM_ACTIVATE: {
            g_windowFocused = (LOWORD(wParam) != WA_INACTIVE);
            UpdateMusicTarget(g_windowFocused ? 420.0f : 320.0f);
            return 0;
        }
        case WM_SIZE: {
            bool minNow = (wParam == SIZE_MINIMIZED);
            if (minNow != g_windowMinimized) {
                g_windowMinimized = minNow;
                UpdateMusicTarget(320.0f);
            }
            UINT w = LOWORD(lParam);
            UINT h = HIWORD(lParam);
            if (w > 0 && h > 0) {
                g_widthDip = w * 96.0f / g_dpi;
                g_heightDip = h * 96.0f / g_dpi;
                if (g_rt) {
                    g_rt->Resize(D2D1::SizeU(w, h));
                }
                RequestRepaint(true);
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            PaintLauncher(hwnd);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!g_trackingMouse) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                g_trackingMouse = true;
            }
            g_mouseDip.x = GET_X_LPARAM(lParam) * 96.0f / g_dpi;
            g_mouseDip.y = GET_Y_LPARAM(lParam) * 96.0f / g_dpi;

            if (g_draggingMusicSlider) {
                UpdateMusicVolumeFromMouseX(g_mouseDip.x);
                return 0;
            }

            int dropIdx = -1;
            HitId next = HitTestClient(g_mouseDip.x, g_mouseDip.y, dropIdx);
            bool needRepaint = (next != g_hoverId || dropIdx != g_hoverDropdownIdx ||
                                next == HitId::StatWins || next == HitId::StatKills ||
                                next == HitId::StatMatches || next == HitId::ServerRow);
            g_hoverId = next;
            g_hoverDropdownIdx = dropIdx;
            if (needRepaint) RequestRepaint(false);
            return 0;
        }
        case WM_MOUSELEAVE:
            g_trackingMouse = false;
            if (!g_draggingMusicSlider) {
                g_mouseDown = false;
                g_hoverId = HitId::None;
                g_hoverDropdownIdx = -1;
                RequestRepaint(false);
            }
            return 0;
        case WM_CAPTURECHANGED:
            if (g_draggingMusicSlider) {
                g_draggingMusicSlider = false;
                SaveSettings(g_dataDir, g_settings);
            }
            return 0;
        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, (g_draggingMusicSlider || IsClickableHit(g_hoverId)) ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        }
        case WM_LBUTTONDOWN: {
            g_mouseDown = true;
            g_mouseDip.x = GET_X_LPARAM(lParam) * 96.0f / g_dpi;
            g_mouseDip.y = GET_Y_LPARAM(lParam) * 96.0f / g_dpi;
            int dropIdx = -1;
            HitId hit = HitTestClient(g_mouseDip.x, g_mouseDip.y, dropIdx);
            g_hoverId = hit;
            g_hoverDropdownIdx = dropIdx;

            if (hit == HitId::MusicSlider) {
                g_draggingMusicSlider = true;
                SetCapture(hwnd);
                UpdateMusicVolumeFromMouseX(g_mouseDip.x);
                return 0;
            }

            RequestRepaint(false);
            return 0;
        }
        case WM_LBUTTONUP: {
            if (g_draggingMusicSlider) {
                g_draggingMusicSlider = false;
                ReleaseCapture();
                SaveSettings(g_dataDir, g_settings);
                g_mouseDown = false;
                RequestRepaint(false);
                return 0;
            }

            bool wasDown = g_mouseDown;
            g_mouseDown = false;
            if (wasDown) {
                g_mouseDip.x = GET_X_LPARAM(lParam) * 96.0f / g_dpi;
                g_mouseDip.y = GET_Y_LPARAM(lParam) * 96.0f / g_dpi;
                int dropIdx = -1;
                HitId hit = HitTestClient(g_mouseDip.x, g_mouseDip.y, dropIdx);
                HandleClick(hwnd, hit, dropIdx);
            }
            RequestRepaint(false);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (g_settingsOpen && g_drawerMode == DrawerMode::Updates && g_notesMaxScroll > 0.0f) {
                short delta = GET_WHEEL_DELTA_WPARAM(wParam);
                g_notesScrollY = std::clamp(g_notesScrollY - (delta / 120.0f) * 32.0f, 0.0f, g_notesMaxScroll);
                RequestRepaint(false);
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                if (g_openDropdown != OpenDropdown::None) {
                    g_openDropdown = OpenDropdown::None;
                    RequestRepaint(true);
                } else if (g_settingsOpen) {
                    SetDrawerOpen(false);
                }
            }
            return 0;
        case WM_TIMER:
            if (wParam == TIMER_PING) {
                CheckServerStatusAsync();
            } else if (wParam == TIMER_PREWARM) {
                KillTimer(hwnd, TIMER_PREWARM);
                PrewarmGameClientAsync();
            }
            return 0;
        case WM_APP_ASSETS_READY:
            UploadBitmapsIfReady();
            RequestRepaint(false);
            return 0;
        case WM_APP_SERVER_STATUS:
            g_serverChecked = true;
            g_serverOnline = (wParam != 0);
            g_serverPingMs = static_cast<int>(lParam);
            RequestRepaint(false);
            return 0;
        case WM_APP_STORAGE_UPDATED:
            LoadCareerFromDisk();
            RequestRepaint(true);
            if (!g_clientRunning.load()) {
                SetTimer(hwnd, TIMER_PREWARM, 400, nullptr);
            }
            return 0;
        case WM_APP_CLIENT_EXITED:
            if (g_hiddenForGame) {
                g_hiddenForGame = false;
                ShowWindow(hwnd, SW_SHOW);
                SetForegroundWindow(hwnd);
            }
            if (wParam == 1) {
                g_errorBannerMsg = L"Failed to start game client process.";
            }
            LoadCareerFromDisk();
            UpdateMusicTarget(480.0f);
            RequestRepaint(true);
            SetTimer(hwnd, TIMER_PREWARM, 900, nullptr);
            return 0;
        case WM_APP_UPDATE_CHECKED: {
            bool manual = (wParam != 0);
            UpdateCheckResult res;
            {
                std::lock_guard<std::mutex> lock(g_updateMutex);
                res = g_lastUpdate;
            }
            const auto& S = GetUiStrings(g_settings.language);
            if (!res.configured) {
                if (manual) {
                    g_updateUiState = "not_configured";
                    g_updateSettingsMsg = S.updateNotConfigured;
                }
            } else if (!res.ok) {
                if (manual) {
                    g_updateUiState = "error";
                    g_updateSettingsMsg = Utf8ToWide(res.error);
                }
            } else if (res.available) {
                g_updateUiState = "available";
                g_updateLatestVer = Utf8ToWide(res.latestVersion);
                g_updateTitle = Utf8ToWide(res.releaseTitle);
                g_updateNotes = Utf8ToWide(res.notes);
                g_updateAssetSize = res.assetSize;
                g_notesScrollY = 0.0f;
                g_updateSettingsMsg = std::wstring(S.updateAvailablePrefix) + g_updateLatestVer + S.updateAvailableSuffix;
            } else if (manual) {
                g_updateUiState = "up_to_date";
                g_updateSettingsMsg = S.upToDate;
            }
            RequestRepaint(true);
            return 0;
        }
        case WM_APP_UPDATE_PROGRESS:
            g_updateUiState = "downloading";
            g_updateProgress = static_cast<int>(wParam);
            g_updateSettingsMsg = std::wstring(GetUiStrings(g_settings.language).downloadingPrefix) + std::to_wstring(g_updateProgress) + L"%";
            RequestRepaint(true);
            return 0;
        case WM_APP_UPDATE_READY: {
            std::wstring newExe;
            bool isSetup = false;
            {
                std::lock_guard<std::mutex> lock(g_updateMutex);
                newExe = g_downloadedUpdatePath;
                isSetup = g_lastUpdate.isInstaller;
            }
            if (!newExe.empty()) {
                std::wstring cmd;
                if (isSetup) {
                    // silent in-place Inno Setup upgrade into current folder + auto-relaunch
                    cmd = L"\"" + newExe + L"\" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART "
                          L"/CLOSEAPPLICATIONS /FORCECLOSEAPPLICATIONS /SP- "
                          L"/DIR=\"" + g_exeDir + L"\" /RELAUNCH=1";
                } else {
                    std::wstring selfPath = GetExePath();
                    cmd = L"\"" + newExe + L"\" --apply-update " +
                        std::to_wstring(GetCurrentProcessId()) + L" \"" + selfPath + L"\"";
                }
                STARTUPINFOW si{};
                si.cb = sizeof(si);
                PROCESS_INFORMATION pi{};
                if (CreateProcessW(
                        newExe.c_str(), cmd.data(),
                        nullptr, nullptr, FALSE, 0, nullptr,
                        fs::path(newExe).parent_path().c_str(),
                        &si, &pi)) {
                    CloseHandle(pi.hThread);
                    CloseHandle(pi.hProcess);
                    CloseLauncherCleanly(hwnd);
                    return 0;
                }
            }
            g_updateUiState = "error";
            g_updateSettingsMsg = L"Failed to launch updater.";
            RequestRepaint(true);
            return 0;
        }
        case WM_APP_UPDATE_FAILED: {
            std::string err;
            {
                std::lock_guard<std::mutex> lock(g_updateMutex);
                err = g_updateError;
            }
            g_updateUiState = "error";
            g_updateSettingsMsg = Utf8ToWide(err);
            RequestRepaint(true);
            return 0;
        }
        case WM_CLOSE:
            CloseLauncherCleanly(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int RunLauncher(HINSTANCE hInstance, int nCmdShow) {
    EnablePerMonitorDpi();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    g_exeDir = GetExeDir();
    g_dataDir = GetAppDataDir();
    g_winUser = GetWindowsUsername();
    g_settings = LoadSettings(g_dataDir);
    g_pak.LoadFromResource(hInstance);
    LoadCareerFromDisk();

    if (!InitDeviceIndependentResources()) {
        MessageBoxW(nullptr, L"Failed to initialize Direct2D.", L"FortWeb Launcher", MB_ICONERROR);
        CoUninitialize();
        return 1;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = LauncherWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = LAUNCHER_WND_CLASS;
    RegisterClassExW(&wc);

    int width = 1024;
    int height = 620;
    int x = (GetSystemMetrics(SM_CXSCREEN) - width) / 2;
    int y = (GetSystemMetrics(SM_CYSCREEN) - height) / 2;

    g_hwnd = CreateWindowExW(
        WS_EX_APPWINDOW,
        wc.lpszClassName,
        L"FortWeb Launcher",
        WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
        x, y, width, height,
        nullptr, nullptr, hInstance, nullptr);

    g_dpi = QueryWindowDpi(g_hwnd);
    int scaledW = static_cast<int>(1024.0f * g_dpi / 96.0f);
    int scaledH = static_cast<int>(620.0f * g_dpi / 96.0f);
    int sx = (GetSystemMetrics(SM_CXSCREEN) - scaledW) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - scaledH) / 2;
    SetWindowPos(g_hwnd, nullptr, sx, sy, scaledW, scaledH, SWP_NOZORDER | SWP_NOACTIVATE);

    RECT rc{};
    GetClientRect(g_hwnd, &rc);
    g_widthDip = rc.right * 96.0f / g_dpi;
    g_heightDip = rc.bottom * 96.0f / g_dpi;

    SetWindowAppId(g_hwnd, LAUNCHER_APP_ID, L"FortWeb Launcher");

    MARGINS shadow{1, 1, 1, 1};
    DwmExtendFrameIntoClientArea(g_hwnd, &shadow);
    DWORD cornerPref = 2;
    DwmSetWindowAttribute(g_hwnd, 33, &cornerPref, sizeof(cornerPref));
    ApplyEmbeddedWindowIcon(g_hwnd, hInstance);

    g_bootStartTime = std::chrono::steady_clock::now();
    g_lastFrameTime = g_bootStartTime;
    g_bootPhase = BootPhase::Radar;

    EnsureDeviceResources(g_hwnd);
    ShowWindow(g_hwnd, nCmdShow);
    UpdateWindow(g_hwnd);

    // decode images, check server/updates, and warm music silently while radar plays
    DecodeAssetsAsync(g_dpi / 96.0f);
    CheckServerStatusAsync();
    CheckForUpdatesAsync(false);
    g_music.Start(g_exeDir, g_pak, g_settings.musicVolume, false);

    SetTimer(g_hwnd, TIMER_PING, 30000, nullptr);
    SetTimer(g_hwnd, TIMER_PREWARM, 250, nullptr);

    // VSync-paced high-FPS animation loop (60/120/144/240Hz); sleeps at 0% CPU when idle
    MSG msg{};
    bool running = true;
    while (running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running) break;

        if (IsAnimating() && g_hwnd && IsWindowVisible(g_hwnd)) {
            StepAnimations();
            PaintLauncher(g_hwnd);
            ValidateRect(g_hwnd, nullptr);
        } else {
            WaitMessage();
            g_lastFrameTime = std::chrono::steady_clock::now();
        }
    }

    g_music.Stop(false);
    DiscardDeviceResources();
    g_radarPylonGeo.Reset();
    g_discordGeo.Reset();
    g_fmtRadarText.Reset();
    g_fmtFooter.Reset();
    g_fmtLink.Reset();
    g_fmtSelect.Reset();
    g_fmtSettingsHead.Reset();
    g_fmtAccount.Reset();
    g_fmtStatLbl.Reset();
    g_fmtStatVal.Reset();
    g_fmtBtn.Reset();
    g_fmtLaunch.Reset();
    g_fmtTinyBold.Reset();
    g_fmtSmallBold.Reset();
    g_fmtSmall.Reset();
    g_fmtBody.Reset();
    g_fmtTitle.Reset();
    g_dwriteFactory.Reset();
    g_d2dFactory.Reset();

    CoUninitialize();
    return 0;
}
