#pragma once

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propvarutil.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace fs = std::filesystem;

constexpr int IDI_APP_ICON = 101;
constexpr int IDR_ASSETS_PAK = 201;

constexpr UINT WM_APP_SERVER_STATUS = WM_APP + 1;
constexpr UINT WM_APP_CLIENT_EXITED = WM_APP + 2;
constexpr UINT WM_APP_STORAGE_UPDATED = WM_APP + 3;
constexpr UINT WM_APP_LANG_CHANGED = WM_APP + 4;
constexpr UINT WM_APP_UPDATE_CHECKED = WM_APP + 5;
constexpr UINT WM_APP_UPDATE_PROGRESS = WM_APP + 6;
constexpr UINT WM_APP_UPDATE_READY = WM_APP + 7;
constexpr UINT WM_APP_UPDATE_FAILED = WM_APP + 8;
constexpr UINT WM_APP_START_GAME = WM_APP + 9;
constexpr UINT WM_APP_ASSETS_READY = WM_APP + 10;

constexpr wchar_t LAUNCHER_WND_CLASS[] = L"FortWebLauncherWindow";
constexpr wchar_t CLIENT_WND_CLASS[] = L"FortWebClientWindow";
constexpr wchar_t LAUNCHER_APP_ID[] = L"KINEX.FortWeb.Launcher";
constexpr wchar_t CLIENT_APP_ID[] = L"KINEX.FortWeb.GameClient";

// shared across --client and --sync so both use identical webview2 environment flags on userdata/client
// 2gb disk cache + 512mb media cache prevents chromium from evicting the ~600mb game assets
constexpr wchar_t CLIENT_WEBVIEW_ARGS[] =
    L"--enable-unsafe-webgpu "
    L"--force-high-performance-gpu "
    L"--disable-frame-rate-limit "
    L"--disable-gpu-vsync "
    L"--disable-background-timer-throttling "
    L"--disable-renderer-backgrounding "
    L"--disable-backgrounding-occluded-windows "
    L"--autoplay-policy=no-user-gesture-required "
    L"--disk-cache-size=2147483648 "
    L"--media-cache-size=536870912 "
    L"--disable-background-networking "
    L"--disable-component-update "
    L"--disable-domain-reliability "
    L"--disable-sync "
    L"--no-first-run "
    L"--disable-default-apps "
    L"--disable-features=CalculateNativeWinOcclusion,msEdgeMouseGestureSupported";

struct LauncherSettings {
    std::string language = "en";
    bool hideAfterLaunch = false;
    float musicVolume = 0.18f;
};

inline void EnablePerMonitorDpi() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return;
    using Fn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    auto fn = reinterpret_cast<Fn>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
    if (fn) {
        fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }
}

inline void SetWindowAppId(HWND hwnd, LPCWSTR appId, LPCWSTR displayName = nullptr) {
    IPropertyStore* store = nullptr;
    if (FAILED(SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(&store))) || !store) {
        return;
    }
    PROPVARIANT pv;
    if (SUCCEEDED(InitPropVariantFromString(appId, &pv))) {
        store->SetValue(PKEY_AppUserModel_ID, pv);
        PropVariantClear(&pv);
    }
    if (displayName) {
        if (SUCCEEDED(InitPropVariantFromString(displayName, &pv))) {
            store->SetValue(PKEY_AppUserModel_RelaunchDisplayNameResource, pv);
            PropVariantClear(&pv);
        }
    }
    store->Release();
}

inline std::wstring GetExePath() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return std::wstring(path);
}

inline std::wstring GetExeDir() {
    return fs::path(GetExePath()).parent_path().wstring();
}

inline std::wstring GetAppDataDir() {
    PWSTR localAppData = nullptr;
    std::wstring base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
        base = (fs::path(localAppData) / L"FortWebLauncher").wstring();
        CoTaskMemFree(localAppData);
    } else {
        base = (fs::path(GetExeDir()) / L"data").wstring();
    }
    std::error_code ec;
    fs::create_directories(base, ec);
    return base;
}

inline std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int size = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), size, nullptr, nullptr);
    return out;
}

inline std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int size = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), size);
    return out;
}

inline std::string ReadTextFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

inline bool WriteTextFileAtomic(const fs::path& p, const std::string& content) {
    std::error_code ec;
    if (!p.parent_path().empty()) {
        fs::create_directories(p.parent_path(), ec);
    }
    fs::path tmp = p;
    tmp += L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out) return false;
    }
    if (!MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

inline void AppendDebugLog(const std::wstring& dataDir, const std::string& line) {
    std::ofstream out(fs::path(dataDir) / L"i18n_debug.log", std::ios::app);
    if (!out) return;
    out << line << "\n";
}

inline void NotifyLauncherStorageUpdated() {
    HWND hLauncher = FindWindowW(LAUNCHER_WND_CLASS, nullptr);
    if (hLauncher) {
        PostMessageW(hLauncher, WM_APP_STORAGE_UPDATED, 0, 0);
    }
}

inline void NotifyClientLanguageChanged() {
    HWND hClient = FindWindowW(CLIENT_WND_CLASS, nullptr);
    if (hClient) {
        PostMessageW(hClient, WM_APP_LANG_CHANGED, 0, 0);
    }
}

inline std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

inline std::string JsonGetString(const std::string& json, const std::string& key, const std::string& fallback = "") {
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) return fallback;
    std::string value;
    for (size_t i = pos + 1; i < json.size(); ++i) {
        if (json[i] == '\\' && i + 1 < json.size()) {
            char next = json[++i];
            if (next == '"' || next == '\\' || next == '/') value.push_back(next);
            else if (next == 'n') value.push_back('\n');
            else if (next == 'r') value.push_back('\r');
            else if (next == 't') value.push_back('\t');
            else if (next == 'u' && i + 4 < json.size()) {
                value += "\\u";
                value.append(json, i + 1, 4);
                i += 4;
            } else {
                value.push_back(next);
            }
        } else if (json[i] == '"') {
            return value;
        } else {
            value.push_back(json[i]);
        }
    }
    return fallback;
}

inline bool JsonGetBool(const std::string& json, const std::string& key, bool fallback = false) {
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    while (++pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) {}
    if (json.compare(pos, 4, "true") == 0) return true;
    if (json.compare(pos, 5, "false") == 0) return false;
    return fallback;
}

inline float JsonGetFloat(const std::string& json, const std::string& key, float fallback = 0.0f) {
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    while (++pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) {}
    if (pos >= json.size()) return fallback;
    char* end = nullptr;
    float val = strtof(json.c_str() + pos, &end);
    if (end == json.c_str() + pos) return fallback;
    return val;
}

inline std::wstring GetWindowsUsername() {
    wchar_t buf[256]{};
    DWORD len = 256;
    if (GetUserNameW(buf, &len) && len > 1) {
        return std::wstring(buf);
    }
    return L"Player";
}

inline bool IsSupportedLanguage(const std::string& lang) {
    return lang == "en" || lang == "es" || lang == "pt" || lang == "fr" ||
           lang == "de" || lang == "pl" || lang == "ru" || lang == "ar" ||
           lang == "ja" || lang == "ko";
}

inline LauncherSettings LoadSettings(const std::wstring& dataDir) {
    LauncherSettings s;
    std::string content = ReadTextFile(fs::path(dataDir) / L"settings.json");
    if (content.empty()) return s;
    std::string lang = JsonGetString(content, "language", "en");
    if (IsSupportedLanguage(lang)) {
        s.language = lang;
    }
    s.hideAfterLaunch = JsonGetBool(content, "hideAfterLaunch", false);
    float vol = JsonGetFloat(content, "musicVolume", 0.18f);
    if (vol < 0.0f) vol = 0.0f;
    if (vol > 1.0f) vol = 1.0f;
    s.musicVolume = vol;
    return s;
}

inline void SaveSettings(const std::wstring& dataDir, const LauncherSettings& s) {
    char volBuf[16];
    snprintf(volBuf, sizeof(volBuf), "%.2f", s.musicVolume);
    std::ostringstream out;
    out << "{\n"
        << "  \"language\": \"" << JsonEscape(s.language) << "\",\n"
        << "  \"hideAfterLaunch\": " << (s.hideAfterLaunch ? "true" : "false") << ",\n"
        << "  \"musicVolume\": " << volBuf << "\n"
        << "}\n";
    WriteTextFileAtomic(fs::path(dataDir) / L"settings.json", out.str());
}

inline void ApplyEmbeddedWindowIcon(HWND hwnd, HINSTANCE hInstance) {
    HICON bigIcon = static_cast<HICON>(LoadImageW(
        hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    HICON smallIcon = static_cast<HICON>(LoadImageW(
        hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    if (bigIcon) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(bigIcon));
    if (smallIcon) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(smallIcon));
}

// syncs fortweb-prefs & career with AppData, requests persistent browser storage, and restores
// graphics prefs from AppData backup if localStorage was missing or reset
inline std::wstring BuildStorageBridgeScript(
    const std::string& pendingPatchJson,
    const std::string& prefsBackupJson,
    bool oneShotSync) {

    std::string escapedPatch = JsonEscape(pendingPatchJson);
    std::string escapedBackup = JsonEscape(prefsBackupJson);

    std::string js = R"JS(
(function() {
    if (window.location.origin !== "https://fortwebgame.net") return;

    function safeParse(str) {
        if (!str) return null;
        try { return JSON.parse(str); } catch { return null; }
    }

    function sendStr(s) {
        try {
            if (window.chrome && window.chrome.webview) {
                window.chrome.webview.postMessage(s);
            }
        } catch {}
    }

    function isCompletePrefs(obj) {
        return !!(obj && typeof obj === "object" && obj.prefs && typeof obj.prefs === "object" &&
            ("quality" in obj.prefs || "picture" in obj.prefs || "volume" in obj.prefs));
    }

    // ask chromium for persistent storage so indexeddb / cache api assets aren't auto-evicted
    try {
        if (navigator.storage && typeof navigator.storage.persist === "function") {
            navigator.storage.persist().catch(function() {});
        }
    } catch {}

    // restore full graphics/game prefs from AppData backup if missing or incomplete
    try {
        const backupRaw = ")JS" + escapedBackup + R"JS(";
        if (backupRaw) {
            const cur = safeParse(localStorage.getItem("fortweb-prefs"));
            const bak = safeParse(backupRaw);
            if (!isCompletePrefs(cur) && isCompletePrefs(bak)) {
                localStorage.setItem("fortweb-prefs", JSON.stringify(bak));
            }
        }
    } catch {}

    function applyPendingPatch(patch) {
        if (!patch || typeof patch !== "object") return false;
        const root = safeParse(localStorage.getItem("fortweb-prefs"));
        // wait until fortweb has initialized a complete prefs object so we never write a partial stub
        if (!isCompletePrefs(root)) return false;

        for (const key of Object.keys(patch)) {
            const val = patch[key];
            if (key === "picture" && val && typeof val === "object") {
                if (!root.prefs.picture || typeof root.prefs.picture !== "object") {
                    root.prefs.picture = {};
                }
                Object.assign(root.prefs.picture, val);
            } else {
                root.prefs[key] = val;
            }
        }
        localStorage.setItem("fortweb-prefs", JSON.stringify(root));
        return true;
    }

    let lastSent = "";
    let lastBackup = "";
    function pushSnapshot(force) {
        const prefsRaw = localStorage.getItem("fortweb-prefs");
        const prefsObj = safeParse(prefsRaw);

        if (isCompletePrefs(prefsObj) && prefsRaw && prefsRaw !== lastBackup) {
            lastBackup = prefsRaw;
            sendStr("PREFS_BACKUP:" + prefsRaw);
        }

        const snap = {
            who: localStorage.getItem("fortweb.career.who") || "",
            prefs: prefsObj,
            career: safeParse(localStorage.getItem("fortweb.career"))
        };
        const serialized = JSON.stringify(snap);
        if (force || serialized !== lastSent) {
            lastSent = serialized;
            sendStr("STORAGE:" + serialized);
        }
    }

    try {
        const patchRaw = ")JS" + escapedPatch + R"JS(";
        if (patchRaw) {
            const pending = safeParse(patchRaw);
            if (pending && applyPendingPatch(pending)) {
                sendStr("PREFS_APPLIED");
            }
        }
    } catch {}
)JS";

    if (oneShotSync) {
        js += R"JS(
    pushSnapshot(true);
    sendStr("SYNC_DONE");
})();
)JS";
    } else {
        js += R"JS(
    let timer = null;
    function schedulePush() {
        if (timer) clearTimeout(timer);
        timer = setTimeout(function() { pushSnapshot(false); }, 300);
    }

    const origSet = Storage.prototype.setItem;
    Storage.prototype.setItem = function(k, v) {
        origSet.apply(this, arguments);
        if (this === window.localStorage && typeof k === "string" && k.indexOf("fortweb") === 0) {
            schedulePush();
        }
    };

    const origRemove = Storage.prototype.removeItem;
    Storage.prototype.removeItem = function(k) {
        origRemove.apply(this, arguments);
        if (this === window.localStorage && typeof k === "string" && k.indexOf("fortweb") === 0) {
            schedulePush();
        }
    };

    pushSnapshot(true);
    window.addEventListener("load", function() { setTimeout(function() { pushSnapshot(true); }, 1200); });
    window.addEventListener("pagehide", function() { pushSnapshot(true); });
    document.addEventListener("visibilitychange", function() {
        if (document.visibilityState === "hidden") pushSnapshot(true);
    });
    setInterval(function() { pushSnapshot(false); }, 4000);
})();
)JS";
    }

    return Utf8ToWide(js);
}

// extracts only {"<lang>": {...}} from game_translations.json so V8 parses ~12KB instead of ~112KB
inline std::string ExtractSingleLanguageJson(const std::string& rawJson, const std::string& lang) {
    if (rawJson.empty() || lang.empty()) return {};

    int depth = 0;
    bool inStr = false;
    bool escape = false;
    size_t n = rawJson.size();

    for (size_t i = 0; i < n; ++i) {
        char c = rawJson[i];
        if (inStr) {
            if (escape) {
                escape = false;
            } else if (c == '\\') {
                escape = true;
            } else if (c == '"') {
                inStr = false;
            }
            continue;
        }

        if (c == '"') {
            // check top-level object keys only (depth == 1)
            if (depth == 1) {
                size_t keyStart = i + 1;
                size_t j = keyStart;
                bool esc = false;
                while (j < n) {
                    if (esc) { esc = false; }
                    else if (rawJson[j] == '\\') { esc = true; }
                    else if (rawJson[j] == '"') { break; }
                    ++j;
                }
                if (j < n && rawJson.compare(keyStart, j - keyStart, lang) == 0) {
                    size_t k = j + 1;
                    while (k < n && (rawJson[k] == ' ' || rawJson[k] == '\t' || rawJson[k] == '\r' || rawJson[k] == '\n')) ++k;
                    if (k < n && rawJson[k] == ':') {
                        ++k;
                        while (k < n && (rawJson[k] == ' ' || rawJson[k] == '\t' || rawJson[k] == '\r' || rawJson[k] == '\n')) ++k;
                        if (k < n && rawJson[k] == '{') {
                            size_t objStart = k;
                            int subDepth = 0;
                            bool subStr = false;
                            bool subEsc = false;
                            for (size_t m = objStart; m < n; ++m) {
                                char sc = rawJson[m];
                                if (subStr) {
                                    if (subEsc) subEsc = false;
                                    else if (sc == '\\') subEsc = true;
                                    else if (sc == '"') subStr = false;
                                    continue;
                                }
                                if (sc == '"') subStr = true;
                                else if (sc == '{') ++subDepth;
                                else if (sc == '}') {
                                    --subDepth;
                                    if (subDepth == 0) {
                                        return "{\"" + lang + "\":" + rawJson.substr(objStart, m - objStart + 1) + "}";
                                    }
                                }
                            }
                        }
                    }
                }
                i = j;
                continue;
            }
            inStr = true;
        } else if (c == '{') {
            ++depth;
        } else if (c == '}') {
            --depth;
        }
    }
    return rawJson;
}

// injects a zero-flicker, React-safe O(1) DOM + 2D-canvas translator supporting live language switching
inline std::wstring BuildGameTranslatorScript(const std::string& lang, const std::string& rawJson, bool dumpMissing) {
    std::string escapedLang = JsonEscape(lang.empty() ? "en" : lang);
    std::string slimJson = (lang.empty() || lang == "en") ? std::string{} : ExtractSingleLanguageJson(rawJson, lang);
    std::string escapedJson = JsonEscape(slimJson);

    std::string js = R"JS(
(function() {
    const NEW_LANG = ")JS" + escapedLang + R"JS(";
    const RAW_JSON = ")JS" + escapedJson + R"JS(";
    const DUMP_MISSING = )JS" + (dumpMissing ? "true" : "false") + R"JS(;

    function sendLog(msg) {
        try {
            if (window.chrome && window.chrome.webview) {
                window.chrome.webview.postMessage("I18N_LOG:" + msg);
            }
        } catch {}
    }

    if (!window.__fwI18n) {
        const SKIP_TAGS = new Set(["SCRIPT", "STYLE", "NOSCRIPT", "TEXTAREA", "INPUT", "CODE", "PRE"]);
        const NUMERIC_ONLY = /^[0-9.,:%+\-\/\s()#]+$/;
        const CACHE_LIMIT = 3000;

        const ctx = {
            lang: "en",
            dumpMissing: false,
            exactMap: new Map(),
            lowerMap: new Map(),
            patterns: [],
            resultCache: new Map(),
            originalText: new WeakMap(),
            lastWritten: new WeakMap(),
            originalAttrs: new WeakMap(),
            observedRoots: new WeakSet(),
            missingSet: new Set(),
            missingTimer: null,
            observer: null,
            started: false,
            translatedCount: 0,
            canvasHits: 0
        };

        function recordMissing(trimmed) {
            if (!ctx.dumpMissing || ctx.missingSet.has(trimmed)) return;
            if (trimmed.length < 2 || trimmed.length > 120) return;
            if (!/[A-Za-z]/.test(trimmed)) return;
            ctx.missingSet.add(trimmed);
            if (!ctx.missingTimer) {
                ctx.missingTimer = setTimeout(function() {
                    ctx.missingTimer = null;
                    try {
                        const out = {};
                        const sorted = Array.from(ctx.missingSet).sort();
                        for (let i = 0; i < sorted.length; ++i) out[sorted[i]] = sorted[i];
                        if (window.chrome && window.chrome.webview) {
                            window.chrome.webview.postMessage("MISSING_STRINGS:" + JSON.stringify(out, null, 2));
                        }
                    } catch {}
                }, 1500);
            }
        }

        function matchCase(source, target) {
            const low = source.toLowerCase();
            if (source === source.toUpperCase() && source !== low) {
                return target.toUpperCase();
            }
            return target;
        }

        function translateCore(trimmed) {
            if (ctx.lang === "en") return null;
            if (trimmed.length < 2 || NUMERIC_ONLY.test(trimmed)) return null;

            const cached = ctx.resultCache.get(trimmed);
            if (cached !== undefined) return cached;

            let out = ctx.exactMap.get(trimmed);
            if (out === undefined) {
                const found = ctx.lowerMap.get(trimmed.toLowerCase());
                if (found !== undefined) {
                    out = matchCase(trimmed, found);
                }
            }

            if (out === undefined && ctx.patterns.length > 0 && trimmed.length <= 180) {
                for (let i = 0; i < ctx.patterns.length; ++i) {
                    const p = ctx.patterns[i];
                    if (p.re.test(trimmed)) {
                        out = matchCase(trimmed, trimmed.replace(p.re, p.rep));
                        break;
                    }
                }
            }

            const finalVal = (out !== undefined && out !== trimmed) ? out : null;
            if (finalVal === null) recordMissing(trimmed);

            if (ctx.resultCache.size >= CACHE_LIMIT) ctx.resultCache.clear();
            ctx.resultCache.set(trimmed, finalVal);
            return finalVal;
        }

        function translateWithPadding(raw) {
            if (!raw || raw.length < 2) return null;
            const trimmed = raw.trim();
            if (trimmed.length < 2) return null;
            const hit = translateCore(trimmed);
            if (hit === null) return null;
            const lead = raw.indexOf(trimmed);
            const trail = lead + trimmed.length;
            return raw.slice(0, lead) + hit + raw.slice(trail);
        }

        function isSkippableParent(node) {
            const parent = node.parentNode;
            if (!parent) return true;
            if (parent.nodeType === 1) {
                const tag = (parent.tagName || "").toUpperCase();
                if (SKIP_TAGS.has(tag)) return true;
                if (parent.isContentEditable) return true;
            }
            return false;
        }

        function translateTextNode(node) {
            const cur = node.nodeValue;
            if (!cur) return;
            if (isSkippableParent(node)) return;

            const last = ctx.lastWritten.get(node);
            if (last !== cur) {
                ctx.originalText.set(node, cur);
            }
            const source = ctx.originalText.get(node) || cur;

            if (ctx.lang === "en") {
                if (cur !== source) {
                    ctx.lastWritten.set(node, source);
                    node.nodeValue = source;
                }
                return;
            }

            if (source.length < 2) return;
            const next = translateWithPadding(source);
            const desired = (next !== null) ? next : source;
            if (desired !== cur) {
                ctx.lastWritten.set(node, desired);
                node.nodeValue = desired;
                ctx.translatedCount++;
            }
        }

        function translateAttr(el, attrName) {
            if (!el.hasAttribute(attrName)) return;
            const cur = el.getAttribute(attrName);
            if (!cur) return;

            let map = ctx.originalAttrs.get(el);
            if (!map) {
                map = {};
                ctx.originalAttrs.set(el, map);
            }
            if (!(attrName in map)) {
                map[attrName] = cur;
            }
            const source = map[attrName];

            if (ctx.lang === "en") {
                if (cur !== source) el.setAttribute(attrName, source);
                return;
            }

            const next = translateWithPadding(source);
            const desired = (next !== null) ? next : source;
            if (desired !== cur) el.setAttribute(attrName, desired);
        }

        function translateAttrs(el) {
            if (!el || el.nodeType !== 1) return;
            const tag = (el.tagName || "").toUpperCase();
            if (SKIP_TAGS.has(tag)) return;
            translateAttr(el, "placeholder");
            translateAttr(el, "title");
        }

        function observeRoot(rootNode) {
            if (!rootNode || ctx.observedRoots.has(rootNode)) return;
            ctx.observedRoots.add(rootNode);
            ctx.observer.observe(rootNode, { childList: true, subtree: true, characterData: true });
        }

        function walkSubtree(rootNode) {
            if (!rootNode) return;
            if (rootNode.nodeType === 3) {
                translateTextNode(rootNode);
                return;
            }
            if (rootNode.nodeType !== 1 && rootNode.nodeType !== 11) return;
            if (rootNode.nodeType === 1) {
                const tag = (rootNode.tagName || "").toUpperCase();
                if (SKIP_TAGS.has(tag)) return;
                translateAttrs(rootNode);
                if (rootNode.shadowRoot) {
                    observeRoot(rootNode.shadowRoot);
                    walkSubtree(rootNode.shadowRoot);
                }
            }

            const walker = document.createTreeWalker(rootNode, NodeFilter.SHOW_TEXT, null);
            let n;
            while ((n = walker.nextNode())) {
                translateTextNode(n);
            }

            if (rootNode.querySelectorAll) {
                const els = rootNode.querySelectorAll("input[placeholder], textarea[placeholder], [title]");
                for (let i = 0; i < els.length; ++i) translateAttrs(els[i]);
            }
        }

        // catch open shadow roots created dynamically
        try {
            const origAttach = Element.prototype.attachShadow;
            if (origAttach) {
                Element.prototype.attachShadow = function(init) {
                    const sr = origAttach.apply(this, arguments);
                    if (sr) {
                        observeRoot(sr);
                        walkSubtree(sr);
                    }
                    return sr;
                };
            }
        } catch {}

        // hook 2d canvas text drawing (fillText, strokeText, measureText)
        try {
            const proto = CanvasRenderingContext2D && CanvasRenderingContext2D.prototype;
            if (proto) {
                if (proto.fillText) {
                    const origFill = proto.fillText;
                    proto.fillText = function(text, x, y, maxWidth) {
                        if (ctx.lang !== "en" && typeof text === "string" && text.length >= 2) {
                            const hit = translateWithPadding(text);
                            if (hit !== null) { text = hit; ctx.canvasHits++; }
                        }
                        return maxWidth === undefined
                            ? origFill.call(this, text, x, y)
                            : origFill.call(this, text, x, y, maxWidth);
                    };
                }
                if (proto.strokeText) {
                    const origStroke = proto.strokeText;
                    proto.strokeText = function(text, x, y, maxWidth) {
                        if (ctx.lang !== "en" && typeof text === "string" && text.length >= 2) {
                            const hit = translateWithPadding(text);
                            if (hit !== null) { text = hit; ctx.canvasHits++; }
                        }
                        return maxWidth === undefined
                            ? origStroke.call(this, text, x, y)
                            : origStroke.call(this, text, x, y, maxWidth);
                    };
                }
                if (proto.measureText) {
                    const origMeasure = proto.measureText;
                    proto.measureText = function(text) {
                        if (ctx.lang !== "en" && typeof text === "string" && text.length >= 2) {
                            const hit = translateWithPadding(text);
                            if (hit !== null) text = hit;
                        }
                        return origMeasure.call(this, text);
                    };
                }
            }
        } catch {}

        ctx.observer = new MutationObserver(function(mutations) {
            if (ctx.lang === "en") return;
            const touched = new Set();
            for (let i = 0; i < mutations.length; ++i) {
                const m = mutations[i];
                if (m.type === "characterData") {
                    touched.add(m.target);
                } else if (m.type === "childList") {
                    const added = m.addedNodes;
                    for (let j = 0; j < added.length; ++j) {
                        touched.add(added[j]);
                    }
                }
            }
            touched.forEach(walkSubtree);
        });

        function startObserving() {
            const rootEl = document.documentElement || document.body;
            if (!rootEl) {
                setTimeout(startObserving, 16);
                return;
            }
            ctx.started = true;
            observeRoot(rootEl);
            walkSubtree(rootEl);

            // short startup sweeps to catch late React/Next hydration, then stop
            let sweeps = 0;
            const sweepTimer = setInterval(function() {
                sweeps++;
                if (document.documentElement && ctx.lang !== "en") {
                    walkSubtree(document.documentElement);
                }
                if (sweeps === 4 || sweeps === 12) {
                    sendLog("sweep=" + sweeps + " url=" + location.href + " lang=" + ctx.lang +
                        " exact=" + ctx.exactMap.size + " domHits=" + ctx.translatedCount +
                        " canvasHits=" + ctx.canvasHits);
                }
                if (sweeps >= 16) clearInterval(sweepTimer);
            }, 500);
        }

        ctx.applyConfig = function(lang, rawJson, dump) {
            ctx.lang = lang || "en";
            ctx.dumpMissing = !!dump;
            ctx.exactMap.clear();
            ctx.lowerMap.clear();
            ctx.patterns = [];
            ctx.resultCache.clear();

            let parseErr = "";
            if (ctx.lang !== "en" && rawJson) {
                try {
                    const all = JSON.parse(rawJson);
                    const bundle = all && all[ctx.lang];
                    if (bundle) {
                        const exactObj = bundle.exact || {};
                        for (const k of Object.keys(exactObj)) {
                            const v = exactObj[k];
                            if (typeof v !== "string") continue;
                            ctx.exactMap.set(k, v);
                            const lk = k.toLowerCase();
                            if (!ctx.lowerMap.has(lk)) ctx.lowerMap.set(lk, v);
                        }
                        const patArr = Array.isArray(bundle.patterns) ? bundle.patterns : [];
                        for (let i = 0; i < patArr.length; ++i) {
                            const p = patArr[i];
                            if (!p || typeof p.match !== "string" || typeof p.replace !== "string") continue;
                            try {
                                ctx.patterns.push({ re: new RegExp(p.match, "i"), rep: p.replace });
                            } catch {}
                        }
                    } else {
                        parseErr = "missing_lang_key";
                    }
                } catch (err) {
                    parseErr = String(err);
                }
            }

            if (ctx.started) {
                if (document.documentElement) walkSubtree(document.documentElement);
            } else if (document.readyState === "loading") {
                document.addEventListener("DOMContentLoaded", startObserving, { once: true });
            } else {
                startObserving();
            }

            sendLog("apply lang=" + ctx.lang + " url=" + location.href + " jsonLen=" + rawJson.length +
                " exact=" + ctx.exactMap.size + " patterns=" + ctx.patterns.length +
                " domHits=" + ctx.translatedCount + (parseErr ? " err=" + parseErr : ""));
        };

        window.__fwI18n = ctx;
    }

    window.__fwI18n.applyConfig(NEW_LANG, RAW_JSON, DUMP_MISSING);
})();
)JS";

    return Utf8ToWide(js);
}
