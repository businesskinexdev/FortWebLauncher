#pragma once

#include "common.h"
#include "mini_json.h"
#include "version.h"

#include <winhttp.h>
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <functional>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

struct UpdateCheckResult {
    bool configured = false;
    bool ok = false;
    bool available = false;
    bool isInstaller = false;
    std::string latestVersion;
    std::string releaseTitle;
    std::string downloadUrl;
    std::string notes;
    int64_t assetSize = 0;
    std::string error;
};

namespace updater {

inline std::tuple<int, int, int> ParseSemver(const std::string& raw) {
    std::string s = raw;
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) {
        s.erase(0, 1);
    }
    int parts[3] = {0, 0, 0};
    int idx = 0;
    for (char c : s) {
        if (c >= '0' && c <= '9') {
            parts[idx] = parts[idx] * 10 + (c - '0');
        } else if (c == '.' && idx < 2) {
            idx++;
        } else {
            break;
        }
    }
    return {parts[0], parts[1], parts[2]};
}

inline bool IsNewerVersion(const std::string& remote, const std::string& local) {
    return ParseSemver(remote) > ParseSemver(local);
}

inline bool EndsWithCI(const std::string& str, const std::string& suffix) {
    if (str.size() < suffix.size()) return false;
    size_t offset = str.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i) {
        char a = str[offset + i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

inline std::string CleanReleaseNotes(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        char c = raw[i];
        if (c == '\r') continue;
        // strip light markdown bold/heading syntax so notes read cleanly in DirectWrite
        if (c == '*' && i + 1 < raw.size() && raw[i + 1] == '*') {
            ++i;
            continue;
        }
        out.push_back(c);
    }
    // trim leading/trailing whitespace
    size_t start = out.find_first_not_of(" \t\n");
    if (start == std::string::npos) return {};
    size_t end = out.find_last_not_of(" \t\n");
    return out.substr(start, end - start + 1);
}

inline bool CrackUrl(const std::wstring& url, std::wstring& host, INTERNET_PORT& port, std::wstring& path, bool& isHttps) {
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256]{};
    wchar_t pathBuf[2048]{};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = 2048;

    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) {
        return false;
    }
    host = hostBuf;
    port = uc.nPort;
    path = pathBuf;
    if (path.empty()) path = L"/";
    isHttps = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    return !host.empty();
}

inline bool HttpGetString(const std::wstring& url, std::string& outBody, DWORD& outStatus) {
    outBody.clear();
    outStatus = 0;

    std::wstring host, path;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    bool isHttps = true;
    if (!CrackUrl(url, host, port, path, isHttps)) return false;

    std::wstring ua = std::wstring(L"FortWebLauncher/") + APP_VERSION_WIDE;
    HINTERNET hSession = WinHttpOpen(
        ua.c_str(),
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!hSession) return false;

    WinHttpSetTimeouts(hSession, 6000, 6000, 6000, 8000);
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    bool ok = false;
    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), port, 0);
    if (hConnect) {
        HINTERNET hRequest = WinHttpOpenRequest(
            hConnect, L"GET", path.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
            isHttps ? WINHTTP_FLAG_SECURE : 0);
        if (hRequest) {
            LPCWSTR headers = L"Accept: application/vnd.github+json, application/json\r\nCache-Control: no-cache\r\n";
            if (WinHttpSendRequest(hRequest, headers, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(hRequest, nullptr)) {
                DWORD statusSize = sizeof(outStatus);
                WinHttpQueryHeaders(
                    hRequest,
                    WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX,
                    &outStatus, &statusSize, WINHTTP_NO_HEADER_INDEX);

                if (outStatus >= 200 && outStatus < 300) {
                    DWORD avail = 0;
                    while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                        std::string chunk(avail, '\0');
                        DWORD read = 0;
                        if (!WinHttpReadData(hRequest, chunk.data(), avail, &read) || read == 0) break;
                        chunk.resize(read);
                        outBody += chunk;
                        if (outBody.size() > 2 * 1024 * 1024) break;
                    }
                    ok = !outBody.empty();
                }
            }
            WinHttpCloseHandle(hRequest);
        }
        WinHttpCloseHandle(hConnect);
    }
    WinHttpCloseHandle(hSession);
    return ok;
}

inline UpdateCheckResult CheckForUpdate() {
    UpdateCheckResult res;
    std::wstring customUrl = UPDATE_CUSTOM_JSON_URL;
    std::wstring ghRepo = UPDATE_GITHUB_REPO;

    if (!customUrl.empty()) {
        res.configured = true;
        std::string body;
        DWORD status = 0;
        if (!HttpGetString(customUrl, body, status)) {
            res.error = "Could not reach update server.";
            return res;
        }
        JsonVal root;
        if (!mini_json::Parse(body, root) || !root.IsObject()) {
            res.error = "Invalid update.json format.";
            return res;
        }
        if (const JsonVal* v = root.Get("version")) res.latestVersion = v->AsString();
        if (const JsonVal* u = root.Get("url")) res.downloadUrl = u->AsString();
        if (const JsonVal* n = root.Get("notes")) res.notes = CleanReleaseNotes(n->AsString());
        if (const JsonVal* t = root.Get("title")) res.releaseTitle = t->AsString();
        if (const JsonVal* sz = root.Get("size")) res.assetSize = sz->AsInt();

        if (res.latestVersion.empty() || res.downloadUrl.empty()) {
            res.error = "Invalid update.json format.";
            return res;
        }
        res.isInstaller = EndsWithCI(res.downloadUrl, "Setup.exe");
        res.ok = true;
        res.available = IsNewerVersion(res.latestVersion, APP_VERSION);
        return res;
    }

    if (!ghRepo.empty() && ghRepo.find(L"YOUR_GITHUB_USER") == std::wstring::npos) {
        res.configured = true;
        std::wstring apiUrl = L"https://api.github.com/repos/" + ghRepo + L"/releases/latest";
        std::string body;
        DWORD status = 0;
        if (!HttpGetString(apiUrl, body, status)) {
            res.error = (status == 404) ? "No releases published yet." : "Could not reach GitHub Releases.";
            return res;
        }

        JsonVal root;
        if (!mini_json::Parse(body, root) || !root.IsObject()) {
            res.error = "Failed to parse GitHub release data.";
            return res;
        }

        std::string tag = root.Get("tag_name") ? root.Get("tag_name")->AsString() : "";
        if (!tag.empty() && (tag[0] == 'v' || tag[0] == 'V')) {
            tag.erase(0, 1);
        }
        res.latestVersion = tag;
        if (const JsonVal* nm = root.Get("name")) res.releaseTitle = nm->AsString();
        if (const JsonVal* bd = root.Get("body")) res.notes = CleanReleaseNotes(bd->AsString());

        // pick FortWeb-Setup.exe (or any *-Setup.exe installer), falling back to raw FortWebLauncher.exe
        std::string setupUrl, rawExeUrl;
        int64_t setupSize = 0, rawExeSize = 0;
        if (const JsonVal* assets = root.Get("assets"); assets && assets->IsArray()) {
            for (const auto& item : assets->arr) {
                if (!item.IsObject()) continue;
                std::string u = item.Get("browser_download_url") ? item.Get("browser_download_url")->AsString() : "";
                int64_t sz = item.Get("size") ? item.Get("size")->AsInt() : 0;
                if (EndsWithCI(u, "/FortWeb-Setup.exe")) {
                    setupUrl = u;
                    setupSize = sz;
                    break;
                }
                if (setupUrl.empty() && EndsWithCI(u, "Setup.exe")) {
                    setupUrl = u;
                    setupSize = sz;
                }
                if (rawExeUrl.empty() && EndsWithCI(u, ".exe") && !EndsWithCI(u, "Setup.exe")) {
                    rawExeUrl = u;
                    rawExeSize = sz;
                }
            }
        }
        if (!setupUrl.empty()) {
            res.downloadUrl = setupUrl;
            res.assetSize = setupSize;
            res.isInstaller = true;
        } else if (!rawExeUrl.empty()) {
            res.downloadUrl = rawExeUrl;
            res.assetSize = rawExeSize;
            res.isInstaller = false;
        }

        if (res.latestVersion.empty() || res.downloadUrl.empty()) {
            res.error = "Release is missing FortWeb-Setup.exe asset.";
            return res;
        }
        res.ok = true;
        res.available = IsNewerVersion(res.latestVersion, APP_VERSION);
        return res;
    }

    res.configured = false;
    res.ok = true;
    res.error = "not_configured";
    return res;
}

inline bool DownloadUpdateFile(
    const std::string& urlUtf8,
    const fs::path& destPath,
    const std::function<void(int)>& onProgress,
    std::string& outError) {

    std::wstring url = Utf8ToWide(urlUtf8);
    std::wstring host, path;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    bool isHttps = true;
    if (!CrackUrl(url, host, port, path, isHttps)) {
        outError = "Invalid update URL.";
        return false;
    }

    std::wstring ua = std::wstring(L"FortWebLauncher/") + APP_VERSION_WIDE;
    HINTERNET hSession = WinHttpOpen(
        ua.c_str(),
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!hSession) {
        outError = "Failed to initialize WinHTTP.";
        return false;
    }

    WinHttpSetTimeouts(hSession, 10000, 10000, 15000, 30000);
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    bool success = false;
    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), port, 0);
    if (hConnect) {
        HINTERNET hRequest = WinHttpOpenRequest(
            hConnect, L"GET", path.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
            isHttps ? WINHTTP_FLAG_SECURE : 0);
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

                uint64_t totalBytes = 0;
                wchar_t lenBuf[64]{};
                DWORD lenSize = sizeof(lenBuf);
                if (WinHttpQueryHeaders(
                        hRequest,
                        WINHTTP_QUERY_CONTENT_LENGTH,
                        WINHTTP_HEADER_NAME_BY_INDEX,
                        lenBuf, &lenSize, WINHTTP_NO_HEADER_INDEX)) {
                    totalBytes = _wcstoui64(lenBuf, nullptr, 10);
                }

                if (statusCode >= 200 && statusCode < 300) {
                    std::ofstream out(destPath, std::ios::binary | std::ios::trunc);
                    if (out) {
                        std::vector<char> buf(32768);
                        uint64_t written = 0;
                        int lastPct = -1;
                        bool firstChunkChecked = false;
                        bool validPe = true;

                        DWORD avail = 0;
                        while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                            DWORD toRead = (std::min)(avail, static_cast<DWORD>(buf.size()));
                            DWORD read = 0;
                            if (!WinHttpReadData(hRequest, buf.data(), toRead, &read) || read == 0) break;

                            if (!firstChunkChecked) {
                                firstChunkChecked = true;
                                if (read < 2 || buf[0] != 'M' || buf[1] != 'Z') {
                                    validPe = false;
                                    break;
                                }
                            }
                            out.write(buf.data(), static_cast<std::streamsize>(read));
                            written += read;

                            if (totalBytes > 0 && onProgress) {
                                int pct = static_cast<int>((written * 100) / totalBytes);
                                if (pct > 100) pct = 100;
                                if (pct != lastPct) {
                                    lastPct = pct;
                                    onProgress(pct);
                                }
                            }
                        }
                        out.flush();
                        out.close();

                        if (!validPe || written < 65536) {
                            DeleteFileW(destPath.c_str());
                            outError = "Downloaded file is not a valid Windows executable.";
                        } else {
                            if (onProgress) onProgress(100);
                            success = true;
                        }
                    } else {
                        outError = "Failed to write temporary update file.";
                    }
                } else {
                    outError = "Download failed (HTTP " + std::to_string(statusCode) + ").";
                }
            } else {
                outError = "Connection failed while downloading update.";
            }
            WinHttpCloseHandle(hRequest);
        }
        WinHttpCloseHandle(hConnect);
    }
    WinHttpCloseHandle(hSession);
    return success;
}

} // namespace updater
