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
#include "ime.h"
#include "tray.h"

#define INJECTED_TAG ((ULONG_PTR)0x1337BEEF)
#define KMOD_CTRL    0x03u
#define KMOD_SHIFT   0x0Cu
#define KMOD_ALT     0x30u
#define KMOD_CAPS    0x40u

#ifdef __GNUC__
__attribute__((used)) void *memset(void *dst, int c, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    while (n--) *d++ = (uint8_t)c;
    return dst;
}
__attribute__((used)) void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--) *d++ = *s++;
    return dst;
}
#endif

static struct {
    HHOOK         hook;
    HWINEVENTHOOK win_hook1, win_hook2;
    DWORD         last_key_tick;
    bool          enabled, caps_lock, cs_armed, cs_blocked;
    uint8_t       mods;
} g_st = { NULL, NULL, NULL, 0, true, false, false, false, 0 };

static INPUT s_in[MAX_INPUTS];
static BYTE  s_ks[256];

bool ime_send_replace(size_t backspaces, const wchar_t *str, size_t len) {
    size_t total = (backspaces + len) * 2;
    if (total == 0 || total > MAX_INPUTS) return total == 0;
    size_t idx = 0;
    for (size_t i = 0; i < backspaces * 2; i++, idx++) {
        s_in[idx].ki.wVk = VK_BACK;
        s_in[idx].ki.wScan = 0;
        s_in[idx].ki.dwFlags = (i & 1) ? KEYEVENTF_KEYUP : 0;
    }
    for (size_t i = 0; i < len * 2; i++, idx++) {
        s_in[idx].ki.wVk = 0;
        s_in[idx].ki.wScan = (WORD)str[i >> 1];
        s_in[idx].ki.dwFlags = KEYEVENTF_UNICODE | ((i & 1) ? KEYEVENTF_KEYUP : 0);
    }
    g_st.last_key_tick = GetTickCount();
    return SendInput((UINT)idx, s_in, sizeof(INPUT)) == (UINT)idx;
}

static inline wchar_t vk_to_char(DWORD vk, DWORD scan, bool shift_down) {
    if (vk >= 'A' && vk <= 'Z')
        return (wchar_t)((shift_down ^ g_st.caps_lock) ? vk : (vk + 32));
    if (vk >= '0' && vk <= '9' && !shift_down)
        return (wchar_t)vk;
    if (!((vk >= '0' && vk <= '9') || (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE) ||
          (vk >= VK_OEM_1 && vk <= VK_OEM_8) || vk == VK_OEM_102))
        return 0;

    s_ks[VK_SHIFT]   = shift_down ? 0x80 : 0;
    s_ks[VK_NUMLOCK] = (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE && (GetKeyState(VK_NUMLOCK) & 1)) ? 1 : 0;
    WCHAR buf[4];
    return (ToUnicode((UINT)vk, (UINT)scan, s_ks, buf, 4, 0x4) == 1) ? buf[0] : 0;
}

static VOID CALLBACK WinEventProc(HWINEVENTHOOK hHook, DWORD event, HWND hwnd,
                                  LONG idObject, LONG idChild, DWORD idThread, DWORD dwmsTime) {
    (void)hHook; (void)hwnd; (void)idObject; (void)idChild; (void)idThread; (void)dwmsTime;
    if (event == EVENT_SYSTEM_FOREGROUND) {
        g_st.mods = 0;
        g_st.cs_armed = g_st.cs_blocked = false;
        g_st.caps_lock = (GetKeyState(VK_CAPITAL) & 1) != 0;
        ime_reset();
        return;
    }
    if (event == EVENT_OBJECT_FOCUS && (GetTickCount() - g_st.last_key_tick) <= 120) return;
    ime_reset();
}

static uint8_t vk_mod_bit(DWORD vk) {
    switch (vk) {
        case VK_LCONTROL: return 0x01; case VK_RCONTROL: return 0x02; case VK_CONTROL: return 0x03;
        case VK_LSHIFT:   return 0x04; case VK_RSHIFT:   return 0x08; case VK_SHIFT:   return 0x0C;
        case VK_LMENU:    return 0x10; case VK_RMENU:    return 0x20; case VK_MENU:    return 0x30;
        case VK_CAPITAL:  return KMOD_CAPS;
        default:          return 0x00;
    }
}

static LRESULT CALLBACK KeyProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode < 0) return CallNextHookEx(g_st.hook, nCode, wParam, lParam);
    KBDLLHOOKSTRUCT *k = (KBDLLHOOKSTRUCT *)lParam;
    if (k->dwExtraInfo == INJECTED_TAG) return CallNextHookEx(g_st.hook, nCode, wParam, lParam);

    bool down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
    bool up   = (wParam == WM_KEYUP   || wParam == WM_SYSKEYUP);
    if (!down && !up) return CallNextHookEx(g_st.hook, nCode, wParam, lParam);

    DWORD vk = k->vkCode;
    uint8_t mb = vk_mod_bit(vk);
    if (mb) {
        if (mb == KMOD_CAPS) {
            if (down) { if (!(g_st.mods & KMOD_CAPS)) { g_st.mods |= KMOD_CAPS; g_st.caps_lock = !g_st.caps_lock; } }
            else g_st.mods &= (uint8_t)~KMOD_CAPS;
        } else if (mb & (KMOD_CTRL | KMOD_SHIFT)) {
            bool prev_cs = (g_st.mods & KMOD_CTRL) && (g_st.mods & KMOD_SHIFT);
            if (down) {
                g_st.mods |= mb;
                if ((mb & KMOD_CTRL)  && !(GetAsyncKeyState(VK_SHIFT)   & 0x8000)) g_st.mods &= (uint8_t)~KMOD_SHIFT;
                if ((mb & KMOD_SHIFT) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000)) g_st.mods &= (uint8_t)~KMOD_CTRL;
                bool cur_cs = (g_st.mods & KMOD_CTRL) && (g_st.mods & KMOD_SHIFT);
                if (!cur_cs) g_st.cs_blocked = false;
                if (!prev_cs && cur_cs && !g_st.cs_blocked) g_st.cs_armed = true;
            } else {
                if (g_st.cs_armed && !g_st.cs_blocked) {
                    g_st.enabled = !g_st.enabled;
                    ime_reset();
                    tray_update(g_st.enabled);
                }
                g_st.mods &= (uint8_t)~mb;
                if (!(g_st.mods & (KMOD_CTRL | KMOD_SHIFT))) g_st.cs_blocked = false;
                g_st.cs_armed = false;
            }
        } else {
            if (down) g_st.mods |= mb; else g_st.mods &= (uint8_t)~mb;
        }
        return CallNextHookEx(g_st.hook, nCode, wParam, lParam);
    }
    if (!down) return CallNextHookEx(g_st.hook, nCode, wParam, lParam);

    g_st.last_key_tick = GetTickCount();
    if (g_st.mods & (KMOD_CTRL | KMOD_SHIFT | KMOD_ALT)) {
        if ((g_st.mods & KMOD_CTRL)  && !(GetAsyncKeyState(VK_CONTROL) & 0x8000)) g_st.mods &= (uint8_t)~KMOD_CTRL;
        if ((g_st.mods & KMOD_SHIFT) && !(GetAsyncKeyState(VK_SHIFT)   & 0x8000)) g_st.mods &= (uint8_t)~KMOD_SHIFT;
        if ((g_st.mods & KMOD_ALT)   && !(GetAsyncKeyState(VK_MENU)    & 0x8000)) g_st.mods &= (uint8_t)~KMOD_ALT;
    }

    bool ctrl_held = (g_st.mods & KMOD_CTRL) != 0, shift_held = (g_st.mods & KMOD_SHIFT) != 0, alt_held = (g_st.mods & KMOD_ALT) != 0;
    if (ctrl_held || shift_held) { g_st.cs_blocked = true; g_st.cs_armed = false; }

    if (vk == VK_F11)  { ime_set_telex(!ime_get_telex()); ime_reset(); return 1; }
    if (!g_st.enabled) { ime_reset(); return CallNextHookEx(g_st.hook, nCode, wParam, lParam); }

    if (vk == VK_BACK && !alt_held) {
        ime_backspace(ctrl_held);
        return CallNextHookEx(g_st.hook, nCode, wParam, lParam);
    }
    if (ctrl_held || (alt_held && !shift_held)) { ime_reset(); return CallNextHookEx(g_st.hook, nCode, wParam, lParam); }
    if (vk == VK_SPACE || vk == VK_RETURN) {
        ime_finish_word(vk == VK_SPACE ? L' ' : L'\n');
        return CallNextHookEx(g_st.hook, nCode, wParam, lParam);
    }
    if ((vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE ||
        vk == VK_ESCAPE || vk == VK_TAB || vk == VK_LWIN || vk == VK_RWIN || vk == VK_APPS) {
        ime_reset();
        return CallNextHookEx(g_st.hook, nCode, wParam, lParam);
    }

    wchar_t ch = vk_to_char(vk, k->scanCode, shift_held);
    if (!ch) return CallNextHookEx(g_st.hook, nCode, wParam, lParam);
    if (!ime_is_word_char(ch)) { ime_finish_word(ch); return CallNextHookEx(g_st.hook, nCode, wParam, lParam); }

    wchar_t out[MAX_WORD + 2];
    size_t out_len = 0;
    intptr_t back = ime_process(ch, out, &out_len);
    if (back >= 0 && !ime_send_replace((size_t)back, out, out_len)) ime_reset();
    return (back >= 0) ? 1 : CallNextHookEx(g_st.hook, nCode, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hI, HINSTANCE hP, LPSTR cmd, int nShow) {
    (void)hP; (void)cmd; (void)nShow;
    HANDLE mtx = CreateMutexW(NULL, TRUE, L"VNIME_SINGLETON");
    if (mtx && GetLastError() == ERROR_ALREADY_EXISTS) return 0;

    ime_init();
    g_st.caps_lock = (GetKeyState(VK_CAPITAL) & 1) != 0;
    for (size_t i = 0; i < MAX_INPUTS; i++) {
        s_in[i].type = INPUT_KEYBOARD;
        s_in[i].ki.dwExtraInfo = INJECTED_TAG;
    }

    tray_init(hI, g_st.enabled);

    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    g_st.hook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyProc, NULL, 0);
    if (!g_st.hook) { tray_cleanup(); return 1; }

    g_st.win_hook1 = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_CAPTURESTART,
                                     NULL, WinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    g_st.win_hook2 = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS,
                                     NULL, WinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0)) DispatchMessageW(&m);

    UnhookWindowsHookEx(g_st.hook);
    if (g_st.win_hook1) UnhookWinEvent(g_st.win_hook1);
    if (g_st.win_hook2) UnhookWinEvent(g_st.win_hook2);
    tray_cleanup();
    return 0;
}

void WINAPI entry(void) { ExitProcess((UINT)WinMain(GetModuleHandleW(NULL), NULL, NULL, 0)); }