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
#include "input_batch.h"

#define KMOD_CTRL    0x03u
#define KMOD_SHIFT   0x0Cu
#define KMOD_ALT     0x30u
#define KMOD_CAPS    0x40u
#define KMOD_WIN     0x80u

static struct {
    HHOOK         hook, mouse_hook;
    HWINEVENTHOOK win_hook1, win_hook2;
    bool          enabled, caps_lock, cs_armed, cs_blocked;
    uint8_t       mods;
} g_st = { .enabled = true };

static BYTE s_ks[256];

static inline wchar_t vk_to_char(DWORD vk, DWORD scan, bool shift_down) {
    if (!((vk >= '0' && vk <= '9') || (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE) ||
          (vk >= VK_OEM_1 && vk <= VK_OEM_8) || vk == VK_OEM_102))
        return 0;

    s_ks[VK_SHIFT]   = shift_down ? 0x80 : 0;
    s_ks[VK_NUMLOCK] = (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE && (GetKeyState(VK_NUMLOCK) & 1)) ? 1 : 0;
    WCHAR buf[4];
    return (ToUnicode((UINT)vk, (UINT)scan, s_ks, buf, 4, 0x4) == 1) ? buf[0] : 0;
}

/* Empty history is a fully reset composition. Avoid repeating writes on
   navigation, focus changes and shortcuts when no text is being tracked. */
static inline void reset_if_active(void) {
    if (ime_has_context()) ime_reset();
}

static VOID CALLBACK WinEventProc(HWINEVENTHOOK hHook, DWORD event, HWND hwnd,
                                  LONG idObject, LONG idChild, DWORD idThread, DWORD dwmsTime) {
    (void)hHook; (void)idObject; (void)idChild; (void)idThread; (void)dwmsTime;
    if (event == EVENT_SYSTEM_FOREGROUND) {
        g_st.mods = 0;
        g_st.cs_armed = g_st.cs_blocked = false;
        g_st.caps_lock = (GetKeyState(VK_CAPITAL) & 1) != 0;
        reset_if_active();
        return;
    }
    /* With no text history, a non-foreground reset is a no-op. */
    if (!ime_has_context()) return;
    if (hwnd) {
        HWND foreground = GetForegroundWindow();
        if (hwnd != foreground && GetAncestor(hwnd, GA_ROOT) != foreground) return;
    }
    /* A real focus change invalidates the old text, even immediately
       after typing. The old 120 ms guard could keep a stale word alive. */
    ime_reset();
}

/* CallNextHookEx ignores its HHOOK argument (Win32 contract). Pass NULL
   rather than load the handle on every forwarded keyboard/mouse event. */
static LRESULT CALLBACK MouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    /* Movement, scrolling and double-click messages are not reset events.
       One bounded bit test covers the eight original button messages. */
    if (wParam == WM_MOUSEMOVE) return CallNextHookEx(NULL, nCode, wParam, lParam);
    WPARAM bit = wParam - WM_LBUTTONDOWN;
    if (nCode >= 0 && bit <= (WM_XBUTTONUP - WM_LBUTTONDOWN) &&
        ((0xCDBu >> bit) & 1u) && ime_has_context()) ime_reset();
    return CallNextHookEx(NULL, nCode, wParam, lParam);
}

static inline uint8_t vk_mod_bit(DWORD vk) {
    static const uint8_t bits[VK_RMENU + 1] = {
        [VK_LCONTROL] = 0x01, [VK_RCONTROL] = 0x02, [VK_CONTROL] = 0x03,
        [VK_LSHIFT] = 0x04, [VK_RSHIFT] = 0x08, [VK_SHIFT] = 0x0C,
        [VK_LMENU] = 0x10, [VK_RMENU] = 0x20, [VK_MENU] = 0x30,
        [VK_CAPITAL] = KMOD_CAPS, [VK_LWIN] = KMOD_WIN, [VK_RWIN] = KMOD_WIN,
    };
    return vk <= VK_RMENU ? bits[vk] : 0;
}

/* Keep the replacement array out of KeyProc's stack frame: forwarded
   key-up, disabled-mode, modifier and shortcut events never need it. */
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static LRESULT process_word_key(wchar_t ch, int nCode, WPARAM wParam, LPARAM lParam) {
    wchar_t out[MAX_REPLACE_CHARS];
    size_t out_len = 0;
    intptr_t back = ime_process(ch, out, &out_len);
    if (back < 0) return CallNextHookEx(NULL, nCode, wParam, lParam);
    if (!ime_send_replace((size_t)back, out, out_len)) ime_reset();
    return 1;
}

static LRESULT CALLBACK KeyProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode < 0) return CallNextHookEx(NULL, nCode, wParam, lParam);
    KBDLLHOOKSTRUCT *k = (KBDLLHOOKSTRUCT *)lParam;
    if (k->dwExtraInfo == INJECTED_TAG) return CallNextHookEx(NULL, nCode, wParam, lParam);

    /* WM_KEYDOWN/UP and WM_SYSKEYDOWN/UP differ only in bits 0/2. */
    if ((wParam & ~(WPARAM)5u) != WM_KEYDOWN)
        return CallNextHookEx(NULL, nCode, wParam, lParam);
    bool down = (wParam & 1u) == 0;
    if (k->flags & LLKHF_INJECTED) {
        if (down) reset_if_active(); /* External macros/accessibility can edit text. */
        return CallNextHookEx(NULL, nCode, wParam, lParam);
    }

    DWORD vk = k->vkCode;
    /* A-Z cannot be a modifier or a hotkey. In the unmodified case,
       avoid all shortcut checks; physical letter key-up needs no IME. */
    if (vk - 'A' < 26u) {
        if (!down) return CallNextHookEx(NULL, nCode, wParam, lParam);
        if (!(g_st.mods & (KMOD_CTRL | KMOD_SHIFT | KMOD_ALT | KMOD_WIN))) {
            if (!g_st.enabled) return CallNextHookEx(NULL, nCode, wParam, lParam);
            return process_word_key((wchar_t)(g_st.caps_lock ? vk : vk + 32), nCode, wParam, lParam);
        }
    }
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
                    reset_if_active();
                    tray_update(g_st.enabled);
                }
                g_st.mods &= (uint8_t)~mb;
                if (!(g_st.mods & (KMOD_CTRL | KMOD_SHIFT))) g_st.cs_blocked = false;
                g_st.cs_armed = false;
            }
        } else {
            if (down) g_st.mods |= mb; else g_st.mods &= (uint8_t)~mb;
            if (mb == KMOD_WIN && down) reset_if_active();
        }
        return CallNextHookEx(NULL, nCode, wParam, lParam);
    }
    if (!down) return CallNextHookEx(NULL, nCode, wParam, lParam);

    if (g_st.mods & (KMOD_CTRL | KMOD_SHIFT | KMOD_ALT | KMOD_WIN)) {
        if ((g_st.mods & KMOD_CTRL)  && !(GetAsyncKeyState(VK_CONTROL) & 0x8000)) g_st.mods &= (uint8_t)~KMOD_CTRL;
        if ((g_st.mods & KMOD_SHIFT) && !(GetAsyncKeyState(VK_SHIFT)   & 0x8000)) g_st.mods &= (uint8_t)~KMOD_SHIFT;
        if ((g_st.mods & KMOD_ALT)   && !(GetAsyncKeyState(VK_MENU)    & 0x8000)) g_st.mods &= (uint8_t)~KMOD_ALT;
        if ((g_st.mods & KMOD_WIN)   && !(GetAsyncKeyState(VK_LWIN)    & 0x8000) &&
                                      !(GetAsyncKeyState(VK_RWIN)    & 0x8000)) g_st.mods &= (uint8_t)~KMOD_WIN;
    }

    bool ctrl_held = (g_st.mods & KMOD_CTRL) != 0, shift_held = (g_st.mods & KMOD_SHIFT) != 0, alt_held = (g_st.mods & KMOD_ALT) != 0;
    if (ctrl_held || shift_held) { g_st.cs_blocked = true; g_st.cs_armed = false; }

    /* Both toggle transitions already clear the composition. Disabled
       key presses cannot create new history; keep modifier logic. */
    if (!g_st.enabled) return CallNextHookEx(NULL, nCode, wParam, lParam);

    if (g_st.mods & KMOD_WIN) {
        reset_if_active();
        return CallNextHookEx(NULL, nCode, wParam, lParam);
    }
    if (vk == VK_BACK && !alt_held) {
        /* Empty context is already reset, including repeated deletions. */
        if (ime_has_context()) ime_backspace(ctrl_held || shift_held);
        return CallNextHookEx(NULL, nCode, wParam, lParam);
    }
    if (ctrl_held || alt_held) { reset_if_active(); return CallNextHookEx(NULL, nCode, wParam, lParam); }
    wchar_t ch;
    /* Letters dominate ordinary typing. They are always word characters,
       so bypass the navigation/delimiter and Unicode paths. */
    if (vk - 'A' < 26u) {
        ch = (wchar_t)((shift_held ^ g_st.caps_lock) ? vk : (vk + 32));
    } else {
        /* Unshifted top-row digits are always literal delimiters. */
        if (!shift_held && vk - '0' < 10u) {
            ime_finish_word((wchar_t)vk);
            return CallNextHookEx(NULL, nCode, wParam, lParam);
        }
        if (vk == VK_SPACE || vk == VK_RETURN) {
            if (vk == VK_SPACE) ime_finish_word(L' ');
            else if (ime_has_context()) {
                ime_finish_word(L'\n');
                ime_reset(); /* Enter can submit/clear the input. */
            }
            return CallNextHookEx(NULL, nCode, wParam, lParam);
        }
        if ((vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE ||
            vk == VK_ESCAPE || vk == VK_TAB || vk == VK_LWIN || vk == VK_RWIN || vk == VK_APPS) {
            reset_if_active();
            return CallNextHookEx(NULL, nCode, wParam, lParam);
        }
        ch = vk_to_char(vk, k->scanCode, shift_held);
        if (!ch) { reset_if_active(); return CallNextHookEx(NULL, nCode, wParam, lParam); }
        if (!ime_is_word_char(ch)) { ime_finish_word(ch); return CallNextHookEx(NULL, nCode, wParam, lParam); }
    }

    return process_word_key(ch, nCode, wParam, lParam);
}

bool hook_start(HINSTANCE hI) {
    g_st.caps_lock = (GetKeyState(VK_CAPITAL) & 1) != 0;

    tray_init(hI, g_st.enabled);

    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    g_st.hook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyProc, NULL, 0);
    if (!g_st.hook) { tray_cleanup(); return false; }
    g_st.mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, MouseProc, NULL, 0);
    if (!g_st.mouse_hook) {
        UnhookWindowsHookEx(g_st.hook);
        tray_cleanup();
        return false;
    }

    g_st.win_hook1 = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_CAPTURESTART,
                                     NULL, WinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    g_st.win_hook2 = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS,
                                     NULL, WinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

    return true;
}

void hook_stop(void) {
    UnhookWindowsHookEx(g_st.hook);
    UnhookWindowsHookEx(g_st.mouse_hook);
    if (g_st.win_hook1) UnhookWinEvent(g_st.win_hook1);
    if (g_st.win_hook2) UnhookWinEvent(g_st.win_hook2);
}
