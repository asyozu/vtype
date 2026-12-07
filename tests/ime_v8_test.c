/* V8: exhaustively extend normalized multi-vowel closed prefixes and
 * compare the incremental boundary path to normalization + full validation.
 * Includes one- and two-consonant codas, semivowels, tones and case. */
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include "../src/engine.c"

bool ime_send_replace(size_t b, const wchar_t *s, size_t n) {
    (void)b; (void)s; (void)n; return true;
}
static uint64_t extensions;
static size_t append(size_t n, const wchar_t *s) {
    while (*s) g_cur.buf[n++] = *s++;
    return n;
}
static void check(size_t n) {
    uint32_t mask;
    if (!validate_vn(g_cur.buf, n, false, &mask) || vowel_count(mask) < 2 ||
        (mask & (1u << (n - 1)))) return;
    g_cur.len = n;
    g_cur.vowels = mask;
    g_cur.vc = vowel_count(mask);
    sync_vowels(-1, 0);
    if (!validate_vn(g_cur.buf, n, false, &mask)) return;
    wchar_t normalized[MAX_WORD];
    for (size_t i = 0; i < n; i++) normalized[i] = g_cur.buf[i];
    for (unsigned c = 0; c < 128; c++) {
        if (is_vowel((wchar_t)c)) continue;
        for (size_t i = 0; i < n; i++) g_cur.buf[i] = normalized[i];
        g_cur.buf[n] = (wchar_t)c;
        g_cur.len = n + 1;
        bool fast = validate_simple_append((wchar_t)c);
        assert(!sync_vowels(-1, 0));
        for (size_t i = 0; i < n; i++) assert(g_cur.buf[i] == normalized[i]);
        assert(fast == is_valid_vn(g_cur.buf, n + 1, false));
        extensions++;
    }
}
int main(void) {
    ime_init();
    const wchar_t *onsets[] = {L"", L"b", L"g", L"G", L"q", L"Q", L"ngh", L"tr", L"Đ"};
    const wchar_t *ends[] = {L"c", L"ch", L"m", L"n", L"ng", L"nh", L"p", L"t", L"C", L"nG", L"cH"};
    for (size_t a = 0; a < sizeof(onsets)/sizeof(*onsets); a++)
        for (int r0 = 0; r0 < 12; r0++) for (int r1 = 0; r1 < 12; r1++)
            for (int r2 = -1; r2 < 12; r2++) for (int t = 0; t < 6; t++)
                for (int up = 0; up < 2; up++)
                    for (size_t b = 0; b < sizeof(ends)/sizeof(*ends); b++) {
                        size_t n = append(0,onsets[a]);
                        g_cur.buf[n++] = V_MAKE(r0,t,up);
                        g_cur.buf[n++] = V_MAKE(r1,(t+r1)%6,up^1);
                        if (r2 >= 0) g_cur.buf[n++] = V_MAKE(r2,(t+r2)%6,up);
                        check(append(n,ends[b]));
                    }
    printf("%" PRIu64 " closed-prefix extensions passed\n",extensions);
    return 0;
}
