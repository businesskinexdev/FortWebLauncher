#include "common.h"
#include "modes.h"

#include <shlwapi.h>
#include <wrl.h>
#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT_PTR TIMER_SYNC_TIMEOUT = 99;
constexpr UINT_PTR TIMER_SYNC_EXIT_FALLBACK = 100;

HWND g_syncHwnd = nullptr;
ComPtr<ICoreWebView2Environment> g_syncEnv;
ComPtr<ICoreWebView2Controller> g_syncController;
ComPtr<ICoreWebView2> g_syncWebview;
std::wstring g_syncDataDir;
bool g_syncClosing = false;

void DestroySyncWindow() {
    if (g_syncHwnd) {
        KillTimer(g_syncHwnd, TIMER_SYNC_TIMEOUT);
        KillTimer(g_syncHwnd, TIMER_SYNC_EXIT_FALLBACK);
        HWND h = g_syncHwnd;
        g_syncHwnd = nullptr;
        DestroyWindow(h);
    }
}

void FinishSync() {
    if (g_syncClosing) return;
    g_syncClosing = true;

    bool waitingForBrowser = false;
    if (g_syncEnv) {
        ComPtr<ICoreWebView2Environment5> env5;
        if (SUCCEEDED(g_syncEnv.As(&env5))) {
            EventRegistrationToken exitToken{};
            if (SUCCEEDED(env5->add_BrowserProcessExited(
                    Callback<ICoreWebView2BrowserProcessExitedEventHandler>(
                        [](ICoreWebView2Environment*, ICoreWebView2BrowserProcessExitedEventArgs*) -> HRESULT {
                            DestroySyncWindow();
                            return S_OK;
                        }).Get(),
                    &exitToken))) {
                waitingForBrowser = true;
            }
        }
    }

    if (g_syncController) {
        g_syncController->Close();
    }
    g_syncWebview.Reset();
    g_syncController.Reset();

    if (waitingForBrowser && g_syncHwnd) {
        SetTimer(g_syncHwnd, TIMER_SYNC_EXIT_FALLBACK, 3000, nullptr);
    } else {
        g_syncEnv.Reset();
        DestroySyncWindow();
    }
}

LRESULT CALLBACK SyncWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_TIMER:
            if (wParam == TIMER_SYNC_TIMEOUT) {
                FinishSync();
            } else if (wParam == TIMER_SYNC_EXIT_FALLBACK) {
                DestroySyncWindow();
            }
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, TIMER_SYNC_TIMEOUT);
            KillTimer(hwnd, TIMER_SYNC_EXIT_FALLBACK);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void InitSyncWebView(HWND hwnd) {
    std::wstring userDataDir = (fs::path(g_syncDataDir) / L"userdata" / L"client").wstring();

    auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    options->put_AdditionalBrowserArguments(CLIENT_WEBVIEW_ARGS);

    CreateCoreWebView2EnvironmentWithOptions(
        nullptr,
        userDataDir.c_str(),
        options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [hwnd](HRESULT envResult, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(envResult) || !env) {
                    FinishSync();
                    return envResult;
                }
                g_syncEnv = env;

                env->CreateCoreWebView2Controller(
                    hwnd,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [](HRESULT ctrlResult, ICoreWebView2Controller* controller) -> HRESULT {
                            if (FAILED(ctrlResult) || !controller) {
                                FinishSync();
                                return ctrlResult;
                            }

                            g_syncController = controller;
                            g_syncController->get_CoreWebView2(&g_syncWebview);

                            // intercept fake path on real origin so we read/write real localStorage with zero network traffic
                            g_syncWebview->AddWebResourceRequestedFilter(
                                L"https://fortwebgame.net/__launcher_sync*",
                                COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);

                            std::string pendingPatch = ReadTextFile(fs::path(g_syncDataDir) / L"pending_prefs.json");
                            std::string prefsBackup = ReadTextFile(fs::path(g_syncDataDir) / L"prefs_backup.json");
                            std::string scriptUtf8 = WideToUtf8(BuildStorageBridgeScript(pendingPatch, prefsBackup, true));
                            std::string html = "<!doctype html><html><head><meta charset='utf-8'></head><body><script>" + scriptUtf8 + "</script></body></html>";

                            EventRegistrationToken reqToken{};
                            g_syncWebview->add_WebResourceRequested(
                                Callback<ICoreWebView2WebResourceRequestedEventHandler>(
                                    [html](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
                                        if (!g_syncEnv) return S_OK;
                                        ComPtr<IStream> stream;
                                        stream.Attach(SHCreateMemStream(
                                            reinterpret_cast<const BYTE*>(html.data()),
                                            static_cast<UINT>(html.size())));
                                        ComPtr<ICoreWebView2WebResourceResponse> resp;
                                        if (SUCCEEDED(g_syncEnv->CreateWebResourceResponse(
                                                stream.Get(), 200, L"OK",
                                                L"Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store",
                                                &resp))) {
                                            args->put_Response(resp.Get());
                                        }
                                        return S_OK;
                                    }).Get(),
                                &reqToken);

                            EventRegistrationToken msgToken{};
                            g_syncWebview->add_WebMessageReceived(
                                Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                    [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                        LPWSTR rawStr = nullptr;
                                        if (SUCCEEDED(args->TryGetWebMessageAsString(&rawStr)) && rawStr) {
                                            std::string text = WideToUtf8(rawStr);
                                            CoTaskMemFree(rawStr);

                                            if (text == "PREFS_APPLIED") {
                                                DeleteFileW((fs::path(g_syncDataDir) / L"pending_prefs.json").c_str());
                                            } else if (text.rfind("PREFS_BACKUP:", 0) == 0) {
                                                std::string payload = text.substr(13);
                                                WriteTextFileAtomic(fs::path(g_syncDataDir) / L"prefs_backup.json", payload);
                                            } else if (text.rfind("STORAGE:", 0) == 0) {
                                                std::string payload = text.substr(8);
                                                WriteTextFileAtomic(fs::path(g_syncDataDir) / L"game_storage.json", payload);
                                                NotifyLauncherStorageUpdated();
                                            } else if (text == "SYNC_DONE") {
                                                FinishSync();
                                            }
                                        }
                                        return S_OK;
                                    }).Get(),
                                &msgToken);

                            g_syncWebview->Navigate(L"https://fortwebgame.net/__launcher_sync");
                            return S_OK;
                        }).Get());

                return S_OK;
            }).Get());
}

} // namespace

int RunStorageSync(HINSTANCE hInstance) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g_syncDataDir = GetAppDataDir();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = SyncWndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"FortWebSyncHiddenWindow";
    RegisterClassExW(&wc);

    // hidden tool window never appears on taskbar
    g_syncHwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        wc.lpszClassName,
        L"",
        WS_POPUP,
        0, 0, 1, 1,
        nullptr, nullptr, hInstance, nullptr);

    SetTimer(g_syncHwnd, TIMER_SYNC_TIMEOUT, 6000, nullptr);
    InitSyncWebView(g_syncHwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_syncWebview.Reset();
    g_syncController.Reset();
    g_syncEnv.Reset();
    CoUninitialize();
    return 0;
}
