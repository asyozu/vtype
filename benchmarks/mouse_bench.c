/* Portable mouse callback benchmark; excludes native OS hook overhead.
   Build with -Itests/winmock. Override IME_SOURCE and MAIN_SOURCE for A/B. */
#define main hook_trace_main
#include "../tests/hook_trace.c"
#undef main
#include <time.h>
#include <stdlib.h>
static volatile uint64_t result;
int main(int argc,char **argv){unsigned n=argc>1?(unsigned)strtoul(argv[1],0,10):20000000;ime_init();for(unsigned w=0;w<3;w++){clock_t t=clock();for(unsigned i=0;i<n;i++){WPARAM msg= w==0?WM_MOUSEMOVE:w==1?(i%100==0?WM_LBUTTONDOWN:WM_MOUSEMOVE):WM_MOUSEMOVE+(i&15);__asm__ volatile("" : "+r"(msg)::"memory");result+=MouseProc(0,msg,0);}printf("%u %.3f %" PRIu64 "\n",w,(double)(clock()-t)*1e9/CLOCKS_PER_SEC/n,result);}return 0;}
