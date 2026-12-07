/* Differential trace of the real keyboard/mouse/focus callbacks with
   controlled Win32 API stubs. Not a native Windows integration test.
   Build: gcc -std=c11 -O3 -Itests/winmock tests/hook_trace.c -o hook_trace
   Override IME_SOURCE and MAIN_SOURCE to compare another version. */
#include <assert.h>
#include <stdio.h>
#include <inttypes.h>
#include <windows.h>
#ifndef IME_SOURCE
#define IME_SOURCE "../src/engine.c"
#endif
#ifndef MAIN_SOURCE
#define MAIN_SOURCE "hook_fixture.h"
#endif
#include IME_SOURCE
/* Do not override the host C library with the production zero-CRT helpers. */
#define memset mock_crt_memset
#define memcpy mock_crt_memcpy
#define memmove mock_crt_memmove
#include MAIN_SOURCE
#undef memset
#undef memcpy
#undef memmove
static uint64_t digest = UINT64_C(14695981039346656037), events, roots, foregrounds, asyncs, nexts, sends, trays;
static uint32_t rng = 0x2c83c9b1u, env;
static void mix(uint64_t x){digest ^= x;digest *= UINT64_C(1099511628211);}
static uint32_t rnd(void){rng ^= rng<<13;rng ^= rng>>17;rng ^= rng<<5;return rng;}
UINT SendInput(UINT n, INPUT *in, int size){
    assert(size == sizeof(INPUT)); sends++; mix(n);
    for(UINT i=0;i<n;i++){mix(in[i].type);mix(in[i].ki.wVk);mix(in[i].ki.wScan);mix(in[i].ki.dwFlags);mix(in[i].ki.time);mix(in[i].ki.dwExtraInfo);}
    return (env & 255u)==9 && n ? n-1 : n;
}
short GetKeyState(int vk){return (short)((env>>(vk&15))&1u);}
short GetAsyncKeyState(int vk){asyncs++;return (env & (1u<<(vk&15))) ? (short)0x8000 : 0;}
int ToUnicode(UINT vk,UINT scan,const BYTE *ks,WCHAR *buf,int n,UINT flags){
    (void)scan;(void)n;(void)flags;mix(vk);mix(ks[VK_SHIFT]);mix(ks[VK_NUMLOCK]);
    if ((env & 63u)==1) return 0;
    buf[0] = vk>= '0' && vk<='9' ? (WCHAR)(ks[VK_SHIFT] ? L'!' : vk) : L'.';
    return 1;
}
HWND GetAncestor(HWND hwnd,UINT flag){(void)flag;roots++;return hwnd;}
HWND GetForegroundWindow(void){foregrounds++;return (HWND)(uintptr_t)(1+(env&1u));}
LRESULT CallNextHookEx(HHOOK h,int code,WPARAM wp,LPARAM lp){(void)h;(void)code;(void)wp;(void)lp;nexts++;return 17;}
void tray_init(HINSTANCE h,bool enabled){(void)h;(void)enabled;}
void tray_cleanup(void){}
void tray_update(bool enabled){trays++;mix(enabled);}
static void entry_state(const HistEntry *e){mix(e->ch);mix(e->rlen);for(size_t i=0;i<e->rlen;i++){mix(e->raw[i]);mix(e->order[i]);}}
static void state(void){
    events++;mix(g_st.enabled);mix(g_st.mods);mix(g_st.caps_lock);mix(g_st.cs_armed);mix(g_st.cs_blocked);
    mix(g_cur.len);mix(g_cur.is_vn);mix(g_hist_head);mix(g_hist_len);
    mix(g_raw_order);mix(g_key_order);mix(g_pending_post_coda_key);
    assert(g_cur.len<=g_hist_len);
    if(!g_hist_len) assert(!g_cur.len && g_cur.is_vn && !g_raw_order && !g_key_order && !g_pending_post_coda_key);
    if(!g_st.enabled) assert(!g_hist_len);
    for(size_t i=0;i<g_cur.len;i++){mix(g_cur.buf[i]);entry_state(&g_cur.ent[i]);assert(g_cur.buf[i]==hist_ptr(g_hist_len-g_cur.len+i)->ch);}
    for(size_t i=0;i<g_hist_len;i++)entry_state(hist_ptr(i));
}
static void key(DWORD vk, WPARAM msg, DWORD flags, ULONG_PTR tag,int code){
    KBDLLHOOKSTRUCT k={.vkCode=vk,.scanCode=vk,.flags=flags,.dwExtraInfo=tag};
    mix(KeyProc(code,msg,(LPARAM)&k));state();
}
static void mouse(WPARAM msg,int code){mix(MouseProc(code,msg,0));state();}
static void focus(DWORD event,HWND hwnd){WinEventProc(NULL,event,hwnd,0,0,0,0);state();}
int main(void){
    ime_init();
    const char *s="GIAOTRINH";
    for(;*s;s++)key((DWORD)*s,WM_KEYDOWN,0,0,0);
    for(unsigned i=0;i<10;i++)key(VK_BACK,WM_KEYDOWN,0,0,0);
    for(unsigned i=0;i<1000;i++){focus(EVENT_OBJECT_FOCUS,(HWND)(uintptr_t)1);mouse(WM_MOUSEMOVE,0);}
    const DWORD vk[]={VK_LCONTROL,VK_RCONTROL,VK_CONTROL,VK_LSHIFT,VK_RSHIFT,VK_SHIFT,VK_LMENU,VK_RMENU,VK_MENU,VK_CAPITAL,VK_LWIN,VK_RWIN,VK_F11,VK_BACK,VK_SPACE,VK_RETURN,VK_PRIOR,VK_DOWN,VK_DELETE,VK_ESCAPE,VK_INSERT,VK_TAB,VK_APPS,VK_OEM_1,VK_NUMPAD0,VK_OEM_102};
    for(unsigned i=0;i<500000;i++){
        uint32_t x=rnd();env=rnd();
        switch(x&15u){
            case 0: case 1: mouse(WM_MOUSEMOVE+((x>>8)&15u),(x&256u)?0:-1);break;
            case 2: focus((x&256u)?EVENT_OBJECT_FOCUS:EVENT_SYSTEM_FOREGROUND+(x>>16)%6,(HWND)(uintptr_t)((x>>12)%3));break;
            default:{
                DWORD k=(x&32u)?(DWORD)('A'+((x>>8)%26)):vk[(x>>8)%(sizeof(vk)/sizeof(*vk))];
                if((x&0x700u)==0x700u)k='0'+((x>>16)%10);
                if((x&0xF0000u)==0xF0000u)k=x>>16; /* unknown virtual keys */
                WPARAM msg=WM_KEYDOWN+((x>>4)&5u);
                if((x&0xF000u)==0xF000u)msg+=2;
                key(k,msg,(x&0x800u)?0:LLKHF_INJECTED,(x&0x1F00000u)==0?INJECTED_TAG:0,(x&0x30000u)==0?-1:0);
                break;
            }
        }
    }
    printf("%" PRIu64 " hook events; trace %016" PRIx64 "; async=%" PRIu64 "; next=%" PRIu64 "; send=%" PRIu64 "; tray=%" PRIu64 "\n",events,digest,asyncs,nexts,sends,trays);
    printf("focus API calls: ancestor=%" PRIu64 "; foreground=%" PRIu64 "\n",roots,foregrounds);
    return 0;
}
