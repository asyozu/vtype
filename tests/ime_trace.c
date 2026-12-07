/* Deterministic equivalence trace. Compile against either version with
 * -DIME_SOURCE='"/path/to/src/ime.c"', then compare stdout byte for byte. */
#include <assert.h>
#include <stdio.h>
#include <inttypes.h>
#ifndef IME_SOURCE
#define IME_SOURCE "../src/engine.c"
#endif
#include IME_SOURCE

static uint64_t digest = UINT64_C(14695981039346656037);
static uint64_t steps;
static uint32_t rng = 0x35bd1831u;
static void mix(uint32_t x) {
    digest ^= x;
    digest *= UINT64_C(1099511628211);
}
static uint32_t rnd(void) {
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return rng;
}
static void entry_trace(const HistEntry *e) {
    mix((uint32_t)e->ch); mix(e->rlen);
    for (size_t j = 0; j < e->rlen; j++) {
        mix((uint32_t)e->raw[j]); mix(e->order[j]);
    }
}
static void state_trace(void) {
#ifdef VTYPE_CHECK_VOWEL_CACHE
    if (g_cur.is_vn) {
        assert(g_cur.len <= MAX_VN_PREFIX + (g_pending_post_coda_key ? 1u : 0u));
        unsigned vc = 0;
        uint32_t mask = 0;
        for (size_t j = 0; j < g_cur.len; j++) {
            if (is_vowel(g_cur.buf[j])) { vc++; mask |= 1u << j; }
        }
        assert(g_cur.vc == vc);
        assert(g_cur.vowels == mask);
    }
#endif
    mix(g_cur.len); mix(g_cur.is_vn); mix(g_hist_head); mix(g_hist_len);
    mix(g_pending_post_coda_key); mix(g_raw_order); mix(g_key_order);
    for (size_t j = 0; j < g_cur.len; j++) {
        mix((uint32_t)g_cur.buf[j]); entry_trace(&g_cur.ent[j]);
    }
    for (size_t j = 0; j < g_hist_len; j++) entry_trace(hist_ptr(j));
}
bool ime_send_replace(size_t backspaces, const wchar_t *str, size_t len) {
    assert(backspaces <= MAX_BACKSPACES && len <= MAX_REPLACE_CHARS);
    mix(0xabcdef01u); mix(backspaces); mix(len);
    for (size_t j = 0; j < len; j++) mix((uint32_t)str[j]);
    return true;
}
static void key(wchar_t ch) {
    mix((uint32_t)ch);
    if (ch == L'\b') ime_backspace(false);
    else if (ch == L'\x01') ime_backspace(true);
    else if (ch == L'\x02') ime_reset();
    else if (!ime_is_word_char(ch)) ime_finish_word(ch);
    else {
        wchar_t out[MAX_REPLACE_CHARS];
        size_t len = 0;
        intptr_t back = ime_process(ch, out, &len);
        assert(len <= MAX_REPLACE_CHARS && (back < 0 || (size_t)back <= MAX_BACKSPACES));
        mix((uint32_t)back); mix(len);
        for (size_t j = 0; j < len; j++) mix((uint32_t)out[j]);
    }
    state_trace(); steps++;
}
static void type(const wchar_t *s) { while (*s) key(*s++); }
int main(void) {
    ime_init();
    const wchar_t *onsets[] = { L"",L"b",L"c",L"ch",L"d",L"dd",L"g",L"gh",L"gi",L"h",L"k",L"kh",L"l",L"m",L"n",L"ng",L"ngh",L"nh",L"p",L"ph",L"q",L"qu",L"r",L"s",L"t",L"th",L"tr",L"v",L"x" };
    const wchar_t *codas[] = { L"",L"c",L"ch",L"m",L"n",L"ng",L"nh",L"p",L"t",L"r",L"s",L"z" };
    const wchar_t *nuclei[] = { L"a",L"aw",L"aa",L"e",L"ee",L"i",L"o",L"oo",L"ow",L"u",L"uw",L"y",L"ai",L"ao",L"au",L"ay",L"ie",L"iee",L"iu",L"oa",L"oai",L"oay",L"oe",L"oi",L"ua",L"ue",L"ui",L"uo",L"uow",L"uoi",L"uoo",L"uyee",L"uowng",L"ye",L"yee",L"yeeu" };
    const wchar_t tones[] = L"sfrxjz";
    const wchar_t alphabet[] = L"aaaaeeeoouuiiwwddsrfxjznmctphgkABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789  ./-\b\b\b\x01\x02";
    /* Structured syllables: early and late shape/tone keys, deletion, delimiters. */
    for (size_t a = 0; a < sizeof(onsets)/sizeof(*onsets); a++)
        for (size_t b = 0; b < sizeof(nuclei)/sizeof(*nuclei); b++)
            for (size_t c = 0; c < sizeof(codas)/sizeof(*codas); c++) {
                ime_reset();
                type(onsets[a]); type(nuclei[b]); type(codas[c]);
                key(tones[(a+b+c) % 6]);
                key(L'w');
                key(tones[(a+b+c+5) % 6]);
                key(L' '); key(L'\b'); key(L'\b');
                key(tones[(a+b+c+1) % 6]);
                key(L'.');
            }
    for (unsigned i = 0; i < 35000; i++) {
        ime_reset();
        unsigned count = 20 + rnd() % 180;
        for (unsigned j = 0; j < count; j++)
            key(alphabet[rnd() % (sizeof(alphabet)/sizeof(*alphabet)-1)]);
        for (unsigned j = 0; j < 90; j++) key(L'\b');
        type(L"giaotrinh.txt tieengs Vieetj");
    }
    /* Compare validator decisions independently over all vowel rows, tones,
       both cases, onset/coda combinations, and complete/prefix modes. */
    wchar_t word[10];
    const wchar_t *starts[] = {L"",L"g",L"q",L"ngh",L"tr",L"xx"};
    for (size_t a = 0; a < sizeof(starts)/sizeof(*starts); a++)
        for (size_t b = 0; b < sizeof(codas)/sizeof(*codas); b++)
            for (int r0 = 0; r0 < 12; r0++)
                for (int r1 = -1; r1 < 12; r1++)
                    for (int r2 = -1; r2 < 12; r2++)
                        for (int tone = 0; tone < 6; tone++) {
                            size_t n = 0;
                            for (const wchar_t *p = starts[a]; *p; p++) word[n++] = *p;
                            word[n++] = V_MAKE(r0,tone,(r0+tone)&1);
                            if (r1 >= 0) word[n++] = V_MAKE(r1,0,r1&1);
                            if (r2 >= 0) word[n++] = V_MAKE(r2,0,r2&1);
                            for (const wchar_t *p = codas[b]; *p; p++) word[n++] = *p;
                            mix(is_valid_vn(word,n,false)); mix(is_valid_vn(word,n,true));
                        }
    printf("%" PRIu64 " key/state checks; trace %016" PRIx64 "\n", steps, digest);
    return 0;
}
