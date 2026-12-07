#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "engine.h"
#include "ui.h"

#include "hook.h"

int WINAPI WinMain(HINSTANCE hI, HINSTANCE hP, LPSTR cmd, int nShow) {
    (void)hP; (void)cmd; (void)nShow;
    HANDLE mtx = CreateMutexW(NULL, TRUE, L"VNIME_SINGLETON");
    if (mtx && GetLastError() == ERROR_ALREADY_EXISTS) return 0;

    ime_init();
    if (!hook_start(hI)) return 1;

    MSG m;
    int status;
    while ((status = GetMessageW(&m, NULL, 0, 0)) > 0) DispatchMessageW(&m);

    hook_stop();
    tray_cleanup();
    return status < 0 ? 1 : 0;
}

void WINAPI entry(void) { ExitProcess((UINT)WinMain(GetModuleHandleW(NULL), NULL, NULL, 0)); }
