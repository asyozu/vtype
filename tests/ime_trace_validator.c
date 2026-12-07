/* Differential validator trace over malformed as well as valid input.
   Compare with V2 using -DIME_SOURCE='"/path/to/ime.c"'. */
#define main original_trace_main
#include "ime_trace.c"
#undef main
int main(void) {
    wchar_t word[12];
    const wchar_t letters[]=L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .-đĐ";
    for (unsigned i=0;i<1500000;i++) {
        size_t n=rnd()%13;
        for(size_t j=0;j<n;j++) {
            uint32_t x=rnd();
            if((x&3u)==0) word[j]=V_MAKE((x>>3)%12,(x>>8)%6,(x>>16)&1);
            else if((x&31u)==1) word[j]=(wchar_t)(x>>16);
            else word[j]=letters[(x>>6)%(sizeof(letters)/sizeof(*letters)-1)];
        }
        mix(is_valid_vn(word,n,false)); mix(is_valid_vn(word,n,true));
    }
    printf("3000000 validator decisions; trace %016" PRIx64 "\n",digest);
    return 0;
}
