/* Minimal Win64-shaped declarations for the portable hook trace, not an SDK.
   Constants and event fields match those used by main.c; no OS behavior is
   emulated beyond the explicitly controlled test functions. */
#ifndef VTYPE_TEST_WINDOWS_H
#define VTYPE_TEST_WINDOWS_H
#include <stdint.h>
#include <stddef.h>
#define WINAPI
#define CALLBACK
#define VOID void
#define TRUE 1
#define FALSE 0
typedef uint32_t DWORD;
typedef uint16_t WORD;
typedef uint8_t BYTE;
typedef wchar_t WCHAR;
typedef uint32_t UINT;
typedef int32_t LONG;
typedef intptr_t LPARAM, LRESULT;
typedef uintptr_t WPARAM, ULONG_PTR;
typedef void *HANDLE, *HWND, *HHOOK, *HWINEVENTHOOK, *HINSTANCE;
typedef char *LPSTR;
typedef struct { WORD wVk, wScan; DWORD dwFlags, time; ULONG_PTR dwExtraInfo; } KEYBDINPUT;
typedef struct { DWORD type; union { KEYBDINPUT ki; uint64_t pad[4]; }; } INPUT;
typedef struct { DWORD vkCode, scanCode, flags, time; ULONG_PTR dwExtraInfo; } KBDLLHOOKSTRUCT;
typedef struct { int unused; } MSG;
typedef LRESULT (*HOOKPROC)(int, WPARAM, LPARAM);
typedef void (*WINEVENTPROC)(HWINEVENTHOOK,DWORD,HWND,LONG,LONG,DWORD,DWORD);
#define INPUT_KEYBOARD 1
#define KEYEVENTF_KEYUP 2
#define KEYEVENTF_UNICODE 4
#define LLKHF_INJECTED 0x10
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_CAPITAL 0x14
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_DOWN 0x28
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_LWIN 0x5B
#define VK_RWIN 0x5C
#define VK_APPS 0x5D
#define VK_NUMPAD0 0x60
#define VK_DIVIDE 0x6F
#define VK_F11 0x7A
#define VK_NUMLOCK 0x90
#define VK_LSHIFT 0xA0
#define VK_RSHIFT 0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU 0xA4
#define VK_RMENU 0xA5
#define VK_OEM_1 0xBA
#define VK_OEM_8 0xDF
#define VK_OEM_102 0xE2
#define WM_KEYDOWN 0x100
#define WM_KEYUP 0x101
#define WM_SYSKEYDOWN 0x104
#define WM_SYSKEYUP 0x105
#define WM_MOUSEMOVE 0x200
#define WM_LBUTTONDOWN 0x201
#define WM_LBUTTONUP 0x202
#define WM_RBUTTONDOWN 0x204
#define WM_RBUTTONUP 0x205
#define WM_MBUTTONDOWN 0x207
#define WM_MBUTTONUP 0x208
#define WM_XBUTTONDOWN 0x20B
#define WM_XBUTTONUP 0x20C
#define EVENT_SYSTEM_FOREGROUND 3
#define EVENT_SYSTEM_CAPTURESTART 8
#define EVENT_OBJECT_FOCUS 0x8005
#define GA_ROOT 2
#define ERROR_ALREADY_EXISTS 183
#define THREAD_PRIORITY_HIGHEST 2
#define WH_KEYBOARD_LL 13
#define WH_MOUSE_LL 14
#define WINEVENT_OUTOFCONTEXT 0
#define WINEVENT_SKIPOWNPROCESS 2
UINT SendInput(UINT, INPUT *, int);
short GetKeyState(int);
short GetAsyncKeyState(int);
int ToUnicode(UINT, UINT, const BYTE *, WCHAR *, int, UINT);
HWND GetAncestor(HWND, UINT);
HWND GetForegroundWindow(void);
LRESULT CallNextHookEx(HHOOK, int, WPARAM, LPARAM);
/* Unused startup/teardown stubs, solely to link the exact main.c. */
static inline HANDLE CreateMutexW(void *a,int b,const WCHAR *c){(void)a;(void)b;(void)c;return NULL;}
static inline DWORD GetLastError(void){return 0;}
static inline HANDLE GetCurrentThread(void){return NULL;}
static inline int SetThreadPriority(HANDLE a,int b){(void)a;(void)b;return 1;}
static inline HHOOK SetWindowsHookExW(int a,HOOKPROC b,HINSTANCE c,DWORD d){(void)a;(void)b;(void)c;(void)d;return NULL;}
static inline int UnhookWindowsHookEx(HHOOK a){(void)a;return 1;}
static inline HWINEVENTHOOK SetWinEventHook(DWORD a,DWORD b,HINSTANCE c,WINEVENTPROC d,DWORD e,DWORD f,DWORD g){(void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;return NULL;}
static inline int UnhookWinEvent(HWINEVENTHOOK a){(void)a;return 1;}
static inline int GetMessageW(MSG *a,HWND b,UINT c,UINT d){(void)a;(void)b;(void)c;(void)d;return 0;}
static inline LRESULT DispatchMessageW(const MSG *a){(void)a;return 0;}
static inline HINSTANCE GetModuleHandleW(const WCHAR *a){(void)a;return NULL;}
static inline void ExitProcess(UINT a){(void)a;}
#endif
