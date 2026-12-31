#include "common.h"
#include "modes.h"
#include "pak_reader.h"

#include <dwmapi.h>
#include <mmsystem.h>
#include <wrl.h>
#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

#include <atomic>
#include <memory>
#include <thread>
#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t GAME_URL[] = L"https://fortwebgame.net/";
constexpr UINT_PTR TIMER_SHUTDOWN_FALLBACK = 77;

HINSTANCE g_clientInstance = nullptr;
HWND g_clientHwnd = nullptr;
ComPtr<ICoreWebView2Environment> g_clientEnv;
ComPtr<ICoreWebView2Controller> g_clientController;
ComPtr<ICoreWebView2> g_clientWebview;
std::wstring g_clientDataDir;
std::wstring g_clientExeDir;
std::string g_clientLang = "en";
std::string g_translationsJson;
std::wstring g_bridgeScriptId;
std::wstring g_i18nScriptId;
bool g_dumpMissingStrings = false;

bool g_webviewReady = false;
bool g_gameStarted = false;
std::atomic<bool> g_startRequested{false};
bool g_isFullscreen = false;
bool g_clientClosing = false;
WINDOWPLACEMENT g_prevPlacement{sizeof(WINDOWPLACEMENT)};
DWORD g_prevStyle = 0;

std::string LoadTranslationsJson(HINSTANCE hInstance) {
    // external file next to exe overrides embedded pak so you can live-edit without rebuilding
    fs::path overridePath = fs::path(g_clientExeDir) / L"game_translations.json";
    if (fs::exists(overridePath)) {
        std::string external = ReadTextFile(overridePath);
        if (!external.empty()) {
            AppendDebugLog(g_clientDataDir, "loaded external game_translations.json (" + std::to_string(external.size()) + " bytes)");
            return external;
        }
    }

    PakArchive pak;
    if (pak.LoadFromResource(hInstance)) {
        std::vector<uint8_t> bytes;
        std::string mime;
        if (pak.Read("assets.local/game_translations.json", bytes, mime)) {
            AppendDebugLog(g_clientDataDir, "loaded packed game_translations.json (" + std::to_string(bytes.size()) + " bytes)");
            return std::string(bytes.begin(), bytes.end());
        }
        AppendDebugLog(g_clientDataDir, "WARN: assets.local/game_translations.json NOT found inside assets.pak");
    } else {
        AppendDebugLog(g_clientDataDir, "WARN: PakArchive::LoadFromResource failed");
    }
    return {};
}

void InjectTranslatorNow() {
    if (!g_clientWebview || !g_gameStarted) return;
    if (g_clientLang == "en" || g_translationsJson.empty()) return;
    std::wstring i18nJs = BuildGameTranslatorScript(g_clientLang, g_translationsJson, g_dumpMissingStrings);
    g_clientWebview->ExecuteScript(i18nJs.c_str(), nullptr);
}

void ApplyLiveLanguageToWebView() {
    if (!g_clientWebview || !g_gameStarted) return;

    LauncherSettings settings = LoadSettings(g_clientDataDir);
    g_clientLang = settings.language;
    if (g_clientLang != "en" && g_translationsJson.empty()) {
        g_translationsJson = LoadTranslationsJson(g_clientInstance);
    }

    AppendDebugLog(g_clientDataDir, "WM_APP_LANG_CHANGED -> " + g_clientLang);

    std::wstring i18nJs = BuildGameTranslatorScript(
        g_clientLang,
        g_clientLang != "en" ? g_translationsJson : "",
        g_dumpMissingStrings);

    if (!g_i18nScriptId.empty()) {
        g_clientWebview->RemoveScriptToExecuteOnDocumentCreated(g_i18nScriptId.c_str());
        g_i18nScriptId.clear();
    }

    if (g_clientLang != "en" && !g_translationsJson.empty()) {
        g_clientWebview->AddScriptToExecuteOnDocumentCreated(
            i18nJs.c_str(),
            Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
                [](HRESULT hr, LPCWSTR id) -> HRESULT {
                    if (SUCCEEDED(hr) && id) g_i18nScriptId = id;
                    return S_OK;
                }).Get());
    }

    g_clientWebview->ExecuteScript(i18nJs.c_str(), nullptr);
}

void StartGameSession() {
    if (g_gameStarted || !g_webviewReady || !g_clientWebview) return;
    g_gameStarted = true;

    // boost priority only once actually playing (idle prewarm stays normal priority)
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    timeBeginPeriod(1);

    DeleteFileW((fs::path(g_clientDataDir) / L"i18n_debug.log").c_str());

    LauncherSettings settings = LoadSettings(g_clientDataDir);
    g_clientLang = settings.language;
    AppendDebugLog(g_clientDataDir, "client start lang=" + g_clientLang);
    if (g_clientLang != "en" && g_translationsJson.empty()) {
        g_translationsJson = LoadTranslationsJson(g_clientInstance);
    }

    if (!g_bridgeScriptId.empty()) {
        g_clientWebview->RemoveScriptToExecuteOnDocumentCreated(g_bridgeScriptId.c_str());
        g_bridgeScriptId.clear();
    }
    if (!g_i18nScriptId.empty()) {
        g_clientWebview->RemoveScriptToExecuteOnDocumentCreated(g_i18nScriptId.c_str());
        g_i18nScriptId.clear();
    }

    std::string pendingPatch = ReadTextFile(fs::path(g_clientDataDir) / L"pending_prefs.json");
    std::string prefsBackup = ReadTextFile(fs::path(g_clientDataDir) / L"prefs_backup.json");
    std::wstring bridgeJs = BuildStorageBridgeScript(pendingPatch, prefsBackup, false);

    bool needI18n = (g_clientLang != "en" && !g_translationsJson.empty());
    auto pendingCount = std::make_shared<std::atomic<int>>(needI18n ? 2 : 1);

    auto maybeNavigate = [pendingCount]() {
        if (pendingCount->fetch_sub(1) == 1 && g_clientWebview) {
            g_clientWebview->Navigate(GAME_URL);
        }
    };

    // register startup scripts in parallel before navigating
    g_clientWebview->AddScriptToExecuteOnDocumentCreated(
        bridgeJs.c_str(),
        Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
            [maybeNavigate](HRESULT hr, LPCWSTR id) -> HRESULT {
                if (SUCCEEDED(hr) && id) g_bridgeScriptId = id;
                maybeNavigate();
                return S_OK;
            }).Get());

    if (needI18n) {
        std::wstring i18nJs = BuildGameTranslatorScript(g_clientLang, g_translationsJson, g_dumpMissingStrings);
        g_clientWebview->AddScriptToExecuteOnDocumentCreated(
            i18nJs.c_str(),
            Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
                [maybeNavigate](HRESULT hr, LPCWSTR id) -> HRESULT {
                    if (SUCCEEDED(hr) && id) g_i18nScriptId = id;
                    maybeNavigate();
                    return S_OK;
                }).Get());
    }
}

void ResizeClientWebView();

void RevealAndStartGame(HWND hwnd) {
    if (g_startRequested.exchange(true)) {
        ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(hwnd);
        return;
    }

    // second ShowWindow bypasses any inherited STARTUPINFO wShowWindow override
    ShowWindow(hwnd, SW_SHOWNORMAL);
    if (!IsWindowVisible(hwnd)) {
        ShowWindow(hwnd, SW_SHOW);
    }
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    UpdateWindow(hwnd);
    SetForegroundWindow(hwnd);

    if (g_clientController) {
        ResizeClientWebView();
        g_clientController->put_IsVisible(TRUE);
        g_clientController->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    }

    if (g_webviewReady) {
        StartGameSession();
    }
}

void SetBorderlessFullscreen(bool enable) {
    if (!g_clientHwnd || g_isFullscreen == enable) return;
    g_isFullscreen = enable;

    if (enable) {
        g_prevStyle = static_cast<DWORD>(GetWindowLongW(g_clientHwnd, GWL_STYLE));
        GetWindowPlacement(g_clientHwnd, &g_prevPlacement);

        HMONITOR mon = MonitorFromWindow(g_clientHwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(mon, &mi);

        // keep WS_SYSMENU + WS_MINIMIZEBOX so taskbar right-click Close / X preview always works
        SetWindowLongW(g_clientHwnd, GWL_STYLE, WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE | WS_CLIPCHILDREN);
        SetWindowPos(
            g_clientHwnd, HWND_TOP,
            mi.rcMonitor.left, mi.rcMonitor.top,
            mi.rcMonitor.right - mi.rcMonitor.left,
            mi.rcMonitor.bottom - mi.rcMonitor.top,
            SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongW(g_clientHwnd, GWL_STYLE, g_prevStyle);
        SetWindowPlacement(g_clientHwnd, &g_prevPlacement);
        SetWindowPos(
            g_clientHwnd, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
}

void ResizeClientWebView() {
    if (!g_clientController || !g_clientHwnd) return;
    RECT bounds{};
    GetClientRect(g_clientHwnd, &bounds);
    g_clientController->put_Bounds(bounds);
}

void FinishClientShutdown() {
    if (g_clientHwnd) {
        KillTimer(g_clientHwnd, TIMER_SHUTDOWN_FALLBACK);
        HWND h = g_clientHwnd;
        g_clientHwnd = nullptr;
        DestroyWindow(h);
    }
}

void BeginCleanShutdown(HWND hwnd) {
    if (g_clientClosing) return;
    g_clientClosing = true;

    ShowWindow(hwnd, SW_HIDE);

    bool waitingForBrowser = false;
    if (g_clientEnv && g_gameStarted) {
        ComPtr<ICoreWebView2Environment5> env5;
        if (SUCCEEDED(g_clientEnv.As(&env5))) {
            EventRegistrationToken exitToken{};
            if (SUCCEEDED(env5->add_BrowserProcessExited(
                    Callback<ICoreWebView2BrowserProcessExitedEventHandler>(
                        [](ICoreWebView2Environment*, ICoreWebView2BrowserProcessExitedEventArgs*) -> HRESULT {
                            FinishClientShutdown();
                            return S_OK;
                        }).Get(),
                    &exitToken))) {
                waitingForBrowser = true;
            }
        }
    }

    if (g_clientController) {
        g_clientController->Close();
    }
    g_clientWebview.Reset();
    g_clientController.Reset();

    if (waitingForBrowser) {
        SetTimer(hwnd, TIMER_SHUTDOWN_FALLBACK, 4500, nullptr);
    } else {
        g_clientEnv.Reset();
        FinishClientShutdown();
    }
}

void InitGameWebView(HWND hwnd) {
    std::wstring userDataDir = (fs::path(g_clientDataDir) / L"userdata" / L"client").wstring();

    auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    options->put_AdditionalBrowserArguments(CLIENT_WEBVIEW_ARGS);

    CreateCoreWebView2EnvironmentWithOptions(
        nullptr,
        userDataDir.c_str(),
        options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [hwnd](HRESULT envResult, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(envResult) || !env) {
                    if (g_startRequested.load()) {
                        MessageBoxW(hwnd, L"WebView2 Runtime is missing.", L"FortWeb", MB_ICONERROR);
                    }
                    PostQuitMessage(1);
                    return envResult;
                }
                g_clientEnv = env;

                env->CreateCoreWebView2Controller(
                    hwnd,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [hwnd](HRESULT ctrlResult, ICoreWebView2Controller* controller) -> HRESULT {
                            if (FAILED(ctrlResult) || !controller) return ctrlResult;

                            g_clientController = controller;
                            g_clientController->get_CoreWebView2(&g_clientWebview);

                            if (!g_startRequested.load()) {
                                g_clientController->put_IsVisible(FALSE);
                            }

                            ComPtr<ICoreWebView2Controller2> ctrl2;
                            if (SUCCEEDED(g_clientController.As(&ctrl2))) {
                                ctrl2->put_DefaultBackgroundColor(COREWEBVIEW2_COLOR{255, 0, 0, 0});
                            }

                            ComPtr<ICoreWebView2Settings> settings;
                            if (SUCCEEDED(g_clientWebview->get_Settings(&settings))) {
                                settings->put_AreDefaultContextMenusEnabled(FALSE);
                                settings->put_AreDevToolsEnabled(TRUE);
                                settings->put_IsStatusBarEnabled(FALSE);
                                settings->put_IsZoomControlEnabled(FALSE);

                                ComPtr<ICoreWebView2Settings3> settings3;
                                if (SUCCEEDED(settings.As(&settings3))) {
                                    settings3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
                                }
                                ComPtr<ICoreWebView2Settings6> settings6;
                                if (SUCCEEDED(settings.As(&settings6))) {
                                    settings6->put_IsSwipeNavigationEnabled(FALSE);
                                }
                            }

                            EventRegistrationToken msgToken{};
                            g_clientWebview->add_WebMessageReceived(
                                Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                    [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                        LPWSTR rawStr = nullptr;
                                        if (SUCCEEDED(args->TryGetWebMessageAsString(&rawStr)) && rawStr) {
                                            std::string text = WideToUtf8(rawStr);
                                            CoTaskMemFree(rawStr);

                                            if (text == "PREFS_APPLIED") {
                                                DeleteFileW((fs::path(g_clientDataDir) / L"pending_prefs.json").c_str());
                                            } else if (text.rfind("PREFS_BACKUP:", 0) == 0) {
                                                std::string payload = text.substr(13);
                                                WriteTextFileAtomic(fs::path(g_clientDataDir) / L"prefs_backup.json", payload);
                                            } else if (text.rfind("STORAGE:", 0) == 0) {
                                                std::string payload = text.substr(8);
                                                WriteTextFileAtomic(fs::path(g_clientDataDir) / L"game_storage.json", payload);
                                                NotifyLauncherStorageUpdated();
                                            } else if (text.rfind("I18N_LOG:", 0) == 0) {
                                                AppendDebugLog(g_clientDataDir, "[js] " + text.substr(9));
                                            } else if (g_dumpMissingStrings && text.rfind("MISSING_STRINGS:", 0) == 0) {
                                                std::string payload = text.substr(16);
                                                WriteTextFileAtomic(fs::path(g_clientExeDir) / L"missing_strings.json", payload);
                                            }
                                        }
                                        return S_OK;
                                    }).Get(),
                                &msgToken);

                            EventRegistrationToken fsToken{};
                            g_clientWebview->add_ContainsFullScreenElementChanged(
                                Callback<ICoreWebView2ContainsFullScreenElementChangedEventHandler>(
                                    [](ICoreWebView2* sender, IUnknown*) -> HRESULT {
                                        BOOL full = FALSE;
                                        sender->get_ContainsFullScreenElement(&full);
                                        SetBorderlessFullscreen(full == TRUE);
                                        return S_OK;
                                    }).Get(),
                                &fsToken);

                            EventRegistrationToken permToken{};
                            g_clientWebview->add_PermissionRequested(
                                Callback<ICoreWebView2PermissionRequestedEventHandler>(
                                    [](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) -> HRESULT {
                                        args->put_State(COREWEBVIEW2_PERMISSION_STATE_ALLOW);
                                        return S_OK;
                                    }).Get(),
                                &permToken);

                            EventRegistrationToken newWinToken{};
                            g_clientWebview->add_NewWindowRequested(
                                Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                                    [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                                        LPWSTR uri = nullptr;
                                        if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
                                            ShellExecuteW(nullptr, L"open", uri, nullptr, nullptr, SW_SHOWNORMAL);
                                            CoTaskMemFree(uri);
                                        }
                                        args->put_Handled(TRUE);
                                        return S_OK;
                                    }).Get(),
                                &newWinToken);

                            ComPtr<ICoreWebView2_4> webview4;
                            if (SUCCEEDED(g_clientWebview.As(&webview4))) {
                                EventRegistrationToken frameToken{};
                                webview4->add_FrameCreated(
                                    Callback<ICoreWebView2FrameCreatedEventHandler>(
                                        [](ICoreWebView2*, ICoreWebView2FrameCreatedEventArgs* args) -> HRESULT {
                                            ComPtr<ICoreWebView2Frame> frame;
                                            if (FAILED(args->get_Frame(&frame)) || !frame) return S_OK;
                                            ComPtr<ICoreWebView2Frame2> frame2;
                                            if (FAILED(frame.As(&frame2))) return S_OK;

                                            EventRegistrationToken fNavToken{};
                                            frame2->add_NavigationCompleted(
                                                Callback<ICoreWebView2FrameNavigationCompletedEventHandler>(
                                                    [frame2](ICoreWebView2Frame*, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
                                                        if (g_gameStarted && g_clientLang != "en" && !g_translationsJson.empty()) {
                                                            std::wstring js = BuildGameTranslatorScript(
                                                                g_clientLang, g_translationsJson, g_dumpMissingStrings);
                                                            frame2->ExecuteScript(js.c_str(), nullptr);
                                                        }
                                                        return S_OK;
                                                    }).Get(),
                                                &fNavToken);
                                            return S_OK;
                                        }).Get(),
                                    &frameToken);
                            }

                            ComPtr<ICoreWebView2_2> webview2;
                            if (SUCCEEDED(g_clientWebview.As(&webview2))) {
                                EventRegistrationToken domToken{};
                                webview2->add_DOMContentLoaded(
                                    Callback<ICoreWebView2DOMContentLoadedEventHandler>(
                                        [](ICoreWebView2*, ICoreWebView2DOMContentLoadedEventArgs*) -> HRESULT {
                                            InjectTranslatorNow();
                                            return S_OK;
                                        }).Get(),
                                    &domToken);
                            }

                            EventRegistrationToken navToken{};
                            g_clientWebview->add_NavigationCompleted(
                                Callback<ICoreWebView2NavigationCompletedEventHandler>(
                                    [](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
                                        InjectTranslatorNow();
                                        return S_OK;
                                    }).Get(),
                                &navToken);

                            EventRegistrationToken keyToken{};
                            g_clientController->add_AcceleratorKeyPressed(
                                Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
                                    [hwnd](ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* args) -> HRESULT {
                                        COREWEBVIEW2_KEY_EVENT_KIND kind{};
                                        args->get_KeyEventKind(&kind);
                                        if (kind != COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN &&
                                            kind != COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN) {
                                            return S_OK;
                                        }

                                        UINT vk = 0;
                                        args->get_VirtualKey(&vk);
                                        bool altDown = (GetKeyState(VK_MENU) & 0x8000) != 0;
                                        bool ctrlDown = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                                        bool shiftDown = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

                                        if (vk == VK_F11 || (vk == VK_RETURN && altDown)) {
                                            SetBorderlessFullscreen(!g_isFullscreen);
                                            args->put_Handled(TRUE);
                                        } else if (vk == VK_F4 && altDown) {
                                            PostMessageW(hwnd, WM_CLOSE, 0, 0);
                                            args->put_Handled(TRUE);
                                        } else if (vk == 'I' && ctrlDown && shiftDown && g_clientWebview) {
                                            g_clientWebview->OpenDevToolsWindow();
                                            args->put_Handled(TRUE);
                                        }
                                        return S_OK;
                                    }).Get(),
                                &keyToken);

                            ResizeClientWebView();
                            g_webviewReady = true;

                            if (g_startRequested.load()) {
                                StartGameSession();
                            }
                            return S_OK;
                        }).Get());

                return S_OK;
            }).Get());
}

LRESULT CALLBACK ClientWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_SIZE:
            ResizeClientWebView();
            return 0;
        case WM_SETFOCUS:
            if (g_clientController && g_startRequested.load()) {
                g_clientController->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
            }
            return 0;
        case WM_APP_START_GAME:
            RevealAndStartGame(hwnd);
            return 0;
        case WM_APP_LANG_CHANGED:
            ApplyLiveLanguageToWebView();
            return 0;
        case WM_TIMER:
            if (wParam == TIMER_SHUTDOWN_FALLBACK) {
                FinishClientShutdown();
            }
            return 0;
        case WM_CLOSE:
            BeginCleanShutdown(hwnd);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, TIMER_SHUTDOWN_FALLBACK);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int RunGameClient(HINSTANCE hInstance, int nCmdShow, bool dumpMissingStrings, bool prewarm, DWORD parentPid) {
    EnablePerMonitorDpi();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    g_clientInstance = hInstance;
    g_clientDataDir = GetAppDataDir();
    g_clientExeDir = GetExeDir();
    g_dumpMissingStrings = dumpMissingStrings;
    g_startRequested.store(!prewarm);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = ClientWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(0, 0, 0));
    wc.lpszClassName = CLIENT_WND_CLASS;
    RegisterClassExW(&wc);

    int width = 1280;
    int height = 720;
    int x = (GetSystemMetrics(SM_CXSCREEN) - width) / 2;
    int y = (GetSystemMetrics(SM_CYSCREEN) - height) / 2;

    g_clientHwnd = CreateWindowExW(
        WS_EX_APPWINDOW,
        wc.lpszClassName,
        L"FortWeb",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        x, y, width, height,
        nullptr, nullptr, hInstance, nullptr);

    SetWindowAppId(g_clientHwnd, CLIENT_APP_ID, L"FortWeb");

    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(g_clientHwnd, 20, &darkMode, sizeof(darkMode));
    ApplyEmbeddedWindowIcon(g_clientHwnd, hInstance);

    if (!prewarm) {
        ShowWindow(g_clientHwnd, nCmdShow);
        UpdateWindow(g_clientHwnd);
    } else if (parentPid != 0) {
        // auto-exit idle prewarm process if launcher exits before user clicks Launch
        std::thread([parentPid]() {
            HANDLE hParent = OpenProcess(SYNCHRONIZE, FALSE, parentPid);
            if (!hParent) return;
            WaitForSingleObject(hParent, INFINITE);
            CloseHandle(hParent);
            if (!g_startRequested.load() && g_clientHwnd) {
                PostMessageW(g_clientHwnd, WM_CLOSE, 0, 0);
            }
        }).detach();
    }

    InitGameWebView(g_clientHwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_clientWebview.Reset();
    g_clientController.Reset();
    g_clientEnv.Reset();

    if (g_gameStarted) {
        timeEndPeriod(1);
    }
    CoUninitialize();
    return 0;
}
