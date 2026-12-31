#pragma once

#include <windows.h>

int RunLauncher(HINSTANCE hInstance, int nCmdShow);
int RunGameClient(HINSTANCE hInstance, int nCmdShow, bool dumpMissingStrings, bool prewarm, DWORD parentPid);
int RunStorageSync(HINSTANCE hInstance);
