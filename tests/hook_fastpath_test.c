/* Compare every letter with all modifier masks, Caps Lock and VI/EN states,
   keydown/up and system key messages. Also cover empty editing. */
#define main hook_trace_main
#include "hook_trace.c"
#undef main
int main(void) {
    ime_init();
    for (unsigned mods=0; mods<256; mods++)
        for (unsigned enabled=0; enabled<2; enabled++)
            for (unsigned caps=0; caps<2; caps++)
                for (DWORD vk='A'; vk<='Z'; vk++)
                    for (unsigned msg=0; msg<4; msg++) {
                        ime_reset();
                        g_st.enabled=enabled!=0; g_st.caps_lock=caps!=0;
                        g_st.mods=(uint8_t)mods;
                        g_st.cs_armed=(mods&KMOD_CTRL)&&(mods&KMOD_SHIFT);
                        g_st.cs_blocked=(vk&1u)!=0;
                        env=(uint32_t)(mods*7919u+vk*17u+msg);
                        if (enabled) {
                            wchar_t out[MAX_REPLACE_CHARS]; size_t n=0;
                            (void)ime_process(L'a',out,&n);
                        }
                        key(vk,WM_KEYDOWN+((msg&2u)<<1)+(msg&1u),0,0,0);
                    }
    g_st.enabled=true; g_st.mods=0; g_st.caps_lock=false;
    g_st.cs_armed=g_st.cs_blocked=false; env=0; ime_reset();
    for (unsigned i=0;i<10000;i++) {
        key(VK_BACK,WM_KEYDOWN,0,0,0);
        key(VK_RETURN,WM_KEYDOWN,0,0,0);
        assert(!ime_has_context());
    }
    /* F11 belongs to the foreground application, in both VI and EN. */
    for (unsigned enabled=0; enabled<2; enabled++) {
        g_st.enabled=enabled!=0; ime_reset();
        if (enabled) key('A',WM_KEYDOWN,0,0,0);
        uint64_t before=nexts, sent=sends;
        key(VK_F11,WM_KEYDOWN,0,0,0);
        key(VK_F11,WM_KEYUP,0,0,0);
        assert(nexts==before+2 && sends==sent && !ime_has_context());
        assert(g_st.enabled==(enabled!=0));
    }
    g_st.enabled=true; ime_reset();
    for (DWORD vk='0'; vk<='9'; vk++) {
        uint64_t before=nexts, sent=sends;
        key('A',WM_KEYDOWN,0,0,0);
        key(vk,WM_KEYDOWN,0,0,0);
        assert(nexts==before+2 && sends==sent && g_cur.len==0);
        assert(hist_ptr(g_hist_len-1)->ch==(wchar_t)vk);
    }
    /* The remaining hotkey toggles VI/EN only, once per chord. */
    uint64_t toggles=trays;
    ime_reset(); env=1u<<(VK_CONTROL&15);
    key(VK_LCONTROL,WM_KEYDOWN,0,0,0);
    env|=1u<<(VK_SHIFT&15);
    key(VK_LSHIFT,WM_KEYDOWN,0,0,0);
    env=1u<<(VK_CONTROL&15);
    key(VK_LSHIFT,WM_KEYUP,0,0,0);
    env=0; key(VK_LCONTROL,WM_KEYUP,0,0,0);
    assert(!g_st.enabled && trays==toggles+1 && !ime_has_context());
    env=1u<<(VK_SHIFT&15);
    key(VK_LSHIFT,WM_KEYDOWN,0,0,0);
    env|=1u<<(VK_CONTROL&15);
    key(VK_LCONTROL,WM_KEYDOWN,0,0,0);
    env=1u<<(VK_SHIFT&15);
    key(VK_LCONTROL,WM_KEYUP,0,0,0);
    env=0; key(VK_LSHIFT,WM_KEYUP,0,0,0);
    assert(g_st.enabled && trays==toggles+2 && !ime_has_context());
    printf("%" PRIu64 " fast-path hook events; trace %016" PRIx64 "\n",events,digest);
    return 0;
}
