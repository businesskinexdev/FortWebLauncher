#include "common.h"
#include "modes.h"

#include <shellapi.h>
#include <string>
#include <thread>

namespace {

int ApplySelfUpdate(int argc, LPWSTR* argv) {
    // args: --apply-update <oldPid> <targetExePath> [--elevated]
    DWORD oldPid = 0;
    std::wstring targetPath;
    bool alreadyElevated = false;

    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--apply-update" && i + 2 < argc) {
            oldPid = wcstoul(argv[i + 1], nullptr, 10);
            targetPath = argv[i + 2];
            i += 2;
        } else if (a == L"--elevated") {
            alreadyElevated = true;
        }
    }

    if (targetPath.empty()) return 1;

    if (oldPid != 0) {
        HANDLE hOld = OpenProcess(SYNCHRONIZE, FALSE, oldPid);
        if (hOld) {
            WaitForSingleObject(hOld, 8000);
            CloseHandle(hOld);
        }
    }

    std::wstring selfPath = GetExePath();
    DWORD lastErr = 0;
    bool copied = false;
    for (int attempt = 0; attempt < 25; ++attempt) {
        if (CopyFileW(selfPath.c_str(), targetPath.c_str(), FALSE)) {
            copied = true;
            break;
        }
        lastErr = GetLastError();
        if (lastErr == ERROR_ACCESS_DENIED) break;
        Sleep(200);
    }

    // fallback UAC prompt if user manually moved launcher into Program Files
    if (!copied && lastErr == ERROR_ACCESS_DENIED && !alreadyElevated) {
        std::wstring params = L"--apply-update 0 \"" + targetPath + L"\" --elevated";
        ShellExecuteW(nullptr, L"runas", selfPath.c_str(), params.c_str(), nullptr, SW_HIDE);
        return 0;
    }

    if (!copied) {
        MessageBoxW(nullptr, L"Could not replace FortWebLauncher.exe during update. Close all FortWeb windows and try again.", L"FortWeb Update", MB_ICONERROR);
        return 1;
    }

    // relaunch updated exe and tell it to delete this temp copy
    std::wstring launchCmd = L"\"" + targetPath + L"\" --cleanup-update \"" + selfPath + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(
            targetPath.c_str(),
            launchCmd.data(),
            nullptr, nullptr, FALSE, 0, nullptr,
            fs::path(targetPath).parent_path().c_str(),
            &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return 0;
}

void CleanupTempUpdateAsync(int argc, LPWSTR* argv) {
    std::wstring tempExe;
    for (int i = 1; i < argc; ++i) {
        if (std::wstring(argv[i]) == L"--cleanup-update" && i + 1 < argc) {
            tempExe = argv[i + 1];
            break;
        }
    }
    if (tempExe.empty()) return;

    std::thread([tempExe]() {
        for (int i = 0; i < 15; ++i) {
            Sleep(400);
            if (DeleteFileW(tempExe.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND) {
                break;
            }
        }
    }).detach();
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR lpCmdLine, int nCmdShow) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    std::wstring cmd = lpCmdLine ? lpCmdLine : L"";
    if (cmd.find(L"--apply-update") != std::wstring::npos && argv) {
        int rc = ApplySelfUpdate(argc, argv);
        LocalFree(argv);
        return rc;
    }
    if (cmd.find(L"--cleanup-update") != std::wstring::npos && argv) {
        CleanupTempUpdateAsync(argc, argv);
    }
    if (argv) LocalFree(argv);

    if (cmd.find(L"--sync") != std::wstring::npos) {
        return RunStorageSync(hInstance);
    }
    if (cmd.find(L"--client") != std::wstring::npos) {
        // separate taskbar icon from launcher
        SetCurrentProcessExplicitAppUserModelID(CLIENT_APP_ID);
        bool dumpStrings = (cmd.find(L"--dump-strings") != std::wstring::npos);
        bool prewarm = (cmd.find(L"--prewarm") != std::wstring::npos);
        DWORD parentPid = 0;
        size_t pidPos = cmd.find(L"--parent-pid ");
        if (pidPos != std::wstring::npos) {
            parentPid = wcstoul(cmd.c_str() + pidPos + 13, nullptr, 10);
        }
        return RunGameClient(hInstance, nCmdShow, dumpStrings, prewarm, parentPid);
    }
    SetCurrentProcessExplicitAppUserModelID(LAUNCHER_APP_ID);
    return RunLauncher(hInstance, nCmdShow);
}
