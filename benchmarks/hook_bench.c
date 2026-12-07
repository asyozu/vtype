/* CPU cost of mocked callbacks, not Windows hook dispatch or OS APIs.
   Build with -Itests/winmock. Override IME_SOURCE and MAIN_SOURCE for A/B. */
#define main hook_trace_main
#include "../tests/hook_trace.c"
#undef main
#include <time.h>
#include <stdlib.h>
static volatile uint64_t observed;
static inline void event(DWORD vk, WPARAM msg) {
    KBDLLHOOKSTRUCT k = {.vkCode=vk,.scanCode=vk};
    observed += (uint64_t)KeyProc(0,msg,(LPARAM)&k);
}
int main(int argc, char **argv) {
    unsigned repeats = argc > 1 ? (unsigned)strtoul(argv[1],0,10) : 100000;
    static const char text[] = "TOOI DDANG GOX TIEENGS VIEETJ VAF MUOONS VIEETS GIAOTRINH";
    for (unsigned workload=0;workload<5;workload++) {
        uint64_t count=0;
        observed=0; nexts=sends=asyncs=trays=0; digest=UINT64_C(14695981039346656037);
        g_st.enabled=workload!=2; g_st.mods=0; g_st.cs_armed=g_st.cs_blocked=g_st.caps_lock=false;
        env=0; ime_init();
        clock_t begin=clock();
        for (unsigned j=0;j<repeats;j++) {
            if (workload==3) {
                for (unsigned i=0;i<100;i++) { observed += MouseProc(0,WM_MOUSEMOVE,0); count++; }
            } else if (workload==4) {
                for (unsigned i=0;i<50;i++) {
                    DWORD vk=i%8==0 ? VK_RETURN : VK_BACK;
                    event(vk,WM_KEYDOWN);event(vk,WM_KEYUP);count+=2;
                }
            } else {
                for (size_t i=0;i<sizeof(text)-1;i++) {
                    DWORD vk=(DWORD)(text[i]==' '?VK_SPACE:text[i]);
                    if (workload==1 && i%7==0) {env=1u<<(VK_SHIFT&15);event(VK_LSHIFT,WM_KEYDOWN);count++;}
                    event(vk,WM_KEYDOWN);event(vk,WM_KEYUP);count+=2;
                    if (workload==1 && i%7==0) {event(VK_LSHIFT,WM_KEYUP);env=0;count++;}
                }
                ime_reset();
            }
        }
        printf("%u, %" PRIu64 ", %.3f, %" PRIu64 ", %" PRIu64 ", %" PRIu64 ", %016" PRIx64 "\n",workload,count,(double)(clock()-begin)*1e9/CLOCKS_PER_SEC/count,(uint64_t)observed,nexts,sends,digest);
    }
    return 0;
}
