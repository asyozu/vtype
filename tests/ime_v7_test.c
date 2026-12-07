/* V7 differential normalization test. Compile with the same source against
 * V6 and V7 via IME_SOURCE; the complete state fingerprint must match.
 * The cached completion check is enabled only on V7. */
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#ifndef IME_SOURCE
#define IME_SOURCE "../src/engine.c"
#endif
#include IME_SOURCE

static uint64_t digest = UINT64_C(14695981039346656037), normalization_checks, completion_checks;
bool ime_send_replace(size_t b, const wchar_t *s, size_t n) {
    (void)b; (void)s; (void)n; return true;
}
static void mix(uint32_t v) { digest ^= v; digest *= UINT64_C(1099511628211); }
static void check_completion(const wchar_t *buf, size_t len) {
    uint32_t mask;
    if (!validate_vn(buf,len,false,&mask)) return;
    bool full = is_valid_vn(buf,len,true);
#ifndef VTYPE_V6_REFERENCE
    assert(validate_complete_cached(buf,len,mask) == full);
#endif
    mix(full);
    completion_checks++;
}
static size_t append(wchar_t *buf, size_t n, const wchar_t *s) {
    while (*s) buf[n++] = *s++;
    return n;
}
static void check_sync(const wchar_t *word, size_t n, uint32_t mask, int tone, wchar_t key) {
    g_cur.len = n;
    g_cur.vowels = mask;
    g_cur.vc = vowel_count(mask);
    g_key_order = 100;
    g_dirty_from = MAX_WORD;
    g_maybe_full_raw = false;
    for (size_t i=0;i<n;i++) {
        g_cur.buf[i]=word[i];
        literal_set(&g_cur.ent[i],word[i],(uint32_t)i+1);
    }
    mix(sync_vowels(tone,key));
    mix((uint32_t)g_dirty_from);
    mix(g_maybe_full_raw);
    for (size_t i=0;i<n;i++) {
        mix((uint32_t)g_cur.buf[i]);
        const HistEntry *e=&g_cur.ent[i];
        mix(e->rlen);
        for(size_t j=0;j<e->rlen;j++){mix((uint32_t)e->raw[j]);mix(e->order[j]);}
    }
    normalization_checks++;
}
int main(void) {
    ime_init();
    const wchar_t *starts[]={L"",L"g",L"G",L"q",L"Q",L"ngh"};
    const wchar_t *codas[]={L"",L"c",L"ch",L"m",L"n",L"ng",L"nh",L"p",L"t",L"CH",L"NG",L"NH"};
    wchar_t buf[MAX_WORD];
    /* All two-vowel row/tone/case combinations, both contiguous and
       separated by a consonant; test every explicit tone and raw-key add. */
    for(size_t a=0;a<sizeof(starts)/sizeof(*starts);a++)
        for(int r0=0;r0<12;r0++) for(int r1=0;r1<12;r1++)
            for(int t0=0;t0<6;t0++) for(int t1=0;t1<6;t1++)
                for(int u=0;u<4;u++) for(int gap=0;gap<2;gap++) for(int coda=0;coda<2;coda++) {
                    size_t n=append(buf,0,starts[a]);
                    uint32_t mask=1u<<n;
                    buf[n++]=V_MAKE(r0,t0,u&1);
                    if(gap)buf[n++]=L'n';
                    mask|=1u<<n;
                    buf[n++]=V_MAKE(r1,t1,u>>1);
                    if(coda)buf[n++]=L'n';
                    for(int t=-1;t<=5;t++) check_sync(buf,n,mask,t,(t0+t1+u)&1?L's':0);
                }
    /* Complete-prefix equivalence across all permitted nuclei lengths,
       tone/case patterns, coda types, and semivowel onsets. */
    const wchar_t *onsets[]={L"",L"b",L"ch",L"d",L"đ",L"g",L"gh",L"h",L"k",L"kh",L"l",L"m",L"n",L"ng",L"ngh",L"nh",L"p",L"ph",L"q",L"r",L"s",L"t",L"th",L"tr",L"v",L"x",L"Q",L"G",L"NGH",L"Đ",L"zz"};
    for(size_t a=0;a<sizeof(onsets)/sizeof(*onsets);a++) {
        size_t first=append(buf,0,onsets[a]);
        check_completion(buf,first);
        for(int r0=0;r0<12;r0++) for(int r1=-1;r1<12;r1++) for(int r2=-1;r2<12;r2++) {
            if(r1<0 && r2>=0)continue;
            for(int t=0;t<6;t++)for(int u=0;u<2;u++) {
                size_t n=first;
                buf[n++]=V_MAKE(r0,t,u);
                if(r1>=0)buf[n++]=V_MAKE(r1,(t+r1)%6,u^1);
                if(r2>=0)buf[n++]=V_MAKE(r2,(t+r2)%6,u);
                for(size_t c=0;c<sizeof(codas)/sizeof(*codas);c++)check_completion(buf,append(buf,n,codas[c]));
            }
        }
    }
    printf("%" PRIu64 " normalization, %" PRIu64 " completion checks; trace %016" PRIx64 "\n",normalization_checks,completion_checks,digest);
    return 0;
}
