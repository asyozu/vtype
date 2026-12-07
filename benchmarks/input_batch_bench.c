/* Construction-only benchmark; does not measure SendInput or the kernel. */
#include <stdio.h>
#include <time.h>
#include <inttypes.h>
#include <stdlib.h>
#include <windows.h>
#include "../src/engine.h"
#ifndef BATCH_SOURCE
#define BATCH_SOURCE "../src/input_batch.h"
#endif
#include BATCH_SOURCE
static INPUT in[MAX_INPUTS];
#ifdef V2_BATCH
static size_t state;
#else
static InputBatchState state;
#endif
static volatile uint64_t checksum;
int main(int argc,char **argv){
    unsigned repeats=argc>1?(unsigned)strtoul(argv[1],NULL,10):3000000;
    wchar_t text[MAX_REPLACE_CHARS];
    for(size_t i=0;i<MAX_REPLACE_CHARS;i++)text[i]=(wchar_t)(0x1EA0+i);
    static const uint8_t backs[]={1,1,1,2,1,1,0,2,3,1,2,2,1,1,1,4};
    static const uint8_t lengths[]={1,2,1,2,2,1,1,3,3,1,3,2,1,2,2,4};
    for(unsigned w=0;w<3;w++){
        clock_t start=clock();
        for(unsigned j=0;j<repeats;j++){
            size_t b=w==0?1:w==1?backs[j&15]:(j*13u)%(MAX_BACKSPACES+1);
            size_t n=w==0?2:w==1?lengths[j&15]:1+(j*17u)%MAX_REPLACE_CHARS;
            size_t total=input_batch_prepare(in,&state,b,text,n);
            /* Force all event writes to be observable without timing an OS call. */
            __asm__ volatile("" : : "g"(in) : "memory");
#ifdef INPUT_BATCH_FIXED_PIVOT
            checksum+=input_batch_begin(in,b)[total-1].ki.wScan;
#else
            checksum+=in[total-1].ki.wScan;
#endif
        }
        double sec=(double)(clock()-start)/CLOCKS_PER_SEC;
        printf("%u, %.3f ns/batch, %" PRIu64 "\n",w,sec*1e9/repeats,checksum);
    }
    return 0;
}
