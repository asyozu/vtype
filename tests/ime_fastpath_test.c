/* Differential checks for V6's incremental validation, modifier tables and
 * normalization fixed point. No Windows APIs or wchar_t library calls. */
#include <assert.h>
#include <stdio.h>
#include <inttypes.h>
#include "../src/engine.c"

bool ime_send_replace(size_t b, const wchar_t *s, size_t n) {
    (void)b; (void)s; (void)n; return true;
}
static uint64_t append_checks, sync_checks, mod_checks;

/* Independent scalar reference for the two supported shape commands. */
static int reference_transition(int mod, int row) {
    if (mod == SHAPE_CIRCUMFLEX) {
        switch (row) {
            case 0: case 1: return 2;
            case 3: return 4;
            case 6: case 8: return 7;
            case 2: return -2;
            case 4: return -5;
            case 7: return -8;
        }
    } else {
        switch (row) {
            case 0: case 2: return 1;
            case 6: case 7: return 8;
            case 9: return 10;
            case 1: return -2;
            case 8: return -8;
            case 10: return -11;
        }
    }
    return -1;
}
static void check_append(size_t n) {
    uint32_t mask;
    if (!n || !validate_vn(g_cur.buf, n, false, &mask)) return;
    for (uint32_t ch = 0; ch < 128; ch++) {
        g_cur.buf[n] = (wchar_t)ch;
        g_cur.len = n + 1;
        g_cur.vowels = mask | ((uint32_t)is_vowel((wchar_t)ch) << n);
        g_cur.vc = vowel_count(g_cur.vowels);
        assert(validate_simple_append((wchar_t)ch) == is_valid_vn(g_cur.buf, n + 1, false));
        append_checks++;
    }
}
static void check_normalization(size_t n) {
    uint32_t mask = 0;
    g_cur.len = n;
    for (size_t i = 0; i < n; i++) if (is_vowel(g_cur.buf[i])) mask |= 1u << i;
    g_cur.vowels = mask;
    g_cur.vc = vowel_count(mask);
    sync_vowels(-1, 0);
    wchar_t once[MAX_WORD];
    for (size_t i = 0; i < n; i++) once[i] = g_cur.buf[i];
    assert(!sync_vowels(-1, 0));
    for (size_t i = 0; i < n; i++) assert(once[i] == g_cur.buf[i]);
    sync_checks++;
}
static size_t append_text(size_t n, const wchar_t *s) {
    for (; *s; s++) g_cur.buf[n++] = *s;
    return n;
}
int main(void) {
    ime_init();
    for (int mod = SHAPE_CIRCUMFLEX; mod <= SHAPE_W; mod++)
        for (int r = 0; r < 12; r++) {
            assert(shape_transition(mod, r) == reference_transition(mod, r));
            mod_checks++;
        }
    const wchar_t *onsets[] = {L"",L"b",L"c",L"ch",L"d",L"đ",L"Đ",L"g",L"gh",L"h",L"k",L"kh",L"l",L"m",L"n",L"ng",L"ngh",L"nh",L"p",L"ph",L"q",L"r",L"s",L"t",L"th",L"tr",L"v",L"x",L"Q",L"NGH",L"cH",L"nG",L"tR",L"Kh"};
    const wchar_t *codas[] = {L"",L"c",L"ch",L"m",L"n",L"ng",L"nh",L"p",L"t",L"C",L"nG",L"cH"};
    for (size_t a=0; a<sizeof(onsets)/sizeof(*onsets); a++) {
        size_t onset = append_text(0,onsets[a]);
        check_append(onset);
        for (int r=0;r<12;r++) for (int t=0;t<6;t++) for (int u=0;u<2;u++) {
            g_cur.buf[onset] = V_MAKE(r,t,u);
            for (size_t c=0;c<sizeof(codas)/sizeof(*codas);c++) {
                size_t n=append_text(onset+1,codas[c]);
                check_append(n);
            }
        }
    }
    /* All one-, two- and three-vowel row combinations; semivowel prefixes,
       coda boundaries, uppercase and multiple independent tone marks. */
    const wchar_t *starts[] = {L"",L"g",L"q",L"Q",L"ngh"};
    for (size_t a=0;a<sizeof(starts)/sizeof(*starts);a++)
        for (int r0=0;r0<12;r0++) for (int r1=-1;r1<12;r1++)
            for (int r2=-1;r2<12;r2++) for (int t=0;t<6;t++)
                for (int c=0;c<2;c++) {
                    if (r1<0 && r2>=0) continue;
                    size_t n=append_text(0,starts[a]);
                    g_cur.buf[n++]=V_MAKE(r0,t,(r0+t)&1);
                    if(r1>=0)g_cur.buf[n++]=V_MAKE(r1,(t+r1)%6,r1&1);
                    if(r2>=0)g_cur.buf[n++]=V_MAKE(r2,(t+r2)%6,r2&1);
                    if(c)g_cur.buf[n++]=L'n';
                    check_normalization(n);
                }
    printf("%" PRIu64 " append, %" PRIu64 " normalization, %" PRIu64 " modifier checks passed\n",append_checks,sync_checks,mod_checks);
    return 0;
}
