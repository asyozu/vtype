#include "tray.h"
#include <shellapi.h>
#include <stdint.h>

#define WM_TRAYICON  (WM_APP + 1)
#define ID_TRAY_EXIT 1001

static NOTIFYICONDATAW g_nid;
static HICON g_icon_vi = NULL, g_icon_en = NULL;
static UINT  g_msg_taskbar = 0;
static bool  g_tray_enabled = true;

static HICON create_solid_icon(HINSTANCE hInst, uint32_t bgra) {
    uint8_t and_mask[64] = {0};
    uint32_t xor_bits[256];
    for (size_t i = 0; i < 256; i++) xor_bits[i] = bgra;
    return CreateIcon(hInst, 16, 16, 1, 32, and_mask, (const BYTE *)xor_bits);
}

static LRESULT CALLBACK TrayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_TRAYICON && (LOWORD(lParam) == WM_RBUTTONUP || LOWORD(lParam) == WM_CONTEXTMENU)) {
        POINT pt; GetCursorPos(&pt); SetForegroundWindow(hwnd);
        HMENU menu = CreatePopupMenu();
        if (menu) {
            AppendMenuW(menu, MF_STRING, ID_TRAY_EXIT, L"Exit");
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
            PostMessageW(hwnd, WM_NULL, 0, 0);
            DestroyMenu(menu);
            if (cmd == ID_TRAY_EXIT) PostQuitMessage(0);
        }
        return 0;
    }
    if (g_msg_taskbar && msg == g_msg_taskbar) {
        g_nid.hIcon = g_tray_enabled ? g_icon_vi : g_icon_en;
        Shell_NotifyIconW(NIM_ADD, &g_nid);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void tray_init(HINSTANCE hInst, bool enabled) {
    g_tray_enabled = enabled;
    WNDCLASSW wc = { .lpfnWndProc = TrayWndProc, .hInstance = hInst, .lpszClassName = L"VNIME_TRAY" };
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(0, L"VNIME_TRAY", L"", 0, 0, 0, 0, 0, NULL, NULL, hInst, NULL);

    g_icon_vi = create_solid_icon(hInst, 0xFFFF0000u); /* Đỏ */
    g_icon_en = create_solid_icon(hInst, 0xFF0000FFu); /* Xanh dương */
    g_msg_taskbar = RegisterWindowMessageW(L"TaskbarCreated");

    g_nid = (NOTIFYICONDATAW){
        .cbSize = sizeof(g_nid), .hWnd = hwnd, .uID = 1,
        .uFlags = NIF_ICON | NIF_MESSAGE, .uCallbackMessage = WM_TRAYICON,
        .hIcon = enabled ? g_icon_vi : g_icon_en
    };
    Shell_NotifyIconW(NIM_ADD, &g_nid);
}

void tray_update(bool enabled) {
    g_tray_enabled = enabled;
    if (!g_nid.hWnd) return;
    g_nid.hIcon = enabled ? g_icon_vi : g_icon_en;
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

void tray_cleanup(void) {
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
}