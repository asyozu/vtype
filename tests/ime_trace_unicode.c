/* Additional differential trace: precomposed Vietnamese and unusual editing
   sequences. Same source can be compiled against a previous IME_SOURCE. */
#define main original_trace_main
#include "ime_trace.c"
#undef main
int main(void) {
    ime_init();
    const wchar_t ascii[] = L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 /.-\b\b\b\x01\x02";
    for (unsigned i=0;i<15000;i++) {
        ime_reset();
        for (unsigned j=0;j<128;j++) {
            uint32_t x = rnd();
            if ((x&7)==0) key(V_MAKE((x>>3)%12,(x>>8)%6,(x>>16)&1));
            else if ((x&31)==1) key((x&32)?L'đ':L'Đ');
            else key(ascii[(x>>5)%(sizeof(ascii)/sizeof(*ascii)-1)]);
        }
        for (unsigned j=0;j<70;j++) key(L'\b');
    }
    printf("%" PRIu64 " key/state checks; trace %016" PRIx64 "\n",steps,digest);
    return 0;
}
