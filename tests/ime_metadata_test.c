/* Rebuild the old mutable character metadata and compare every code unit. */
#include <assert.h>
#include <stdio.h>
#include "../src/engine.c"
bool ime_send_replace(size_t b, const wchar_t *s, size_t n) { (void)b; (void)s; (void)n; return true; }
static uint16_t reference[65536];
int main(void) {
    ime_init();
    for (wchar_t c = L'a'; c <= L'z'; c++) {
        reference[c] = (uint16_t)(CM_WORD | ((uint16_t)c << 9));
        reference[c-32] = reference[c] | CM_UPPER;
    }
    reference[L'đ'] = (uint16_t)(CM_WORD | ((uint16_t)L'd' << 9));
    reference[L'Đ'] = reference[L'đ'] | CM_UPPER;
    for (size_t r=0; r<12; r++) for(size_t t=0;t<6;t++) for(size_t u=0;u<2;u++) {
        wchar_t c = V_MAKE(r,t,u);
        reference[c] = (uint16_t)((r+1) | (t<<4) | (u ? CM_UPPER : 0) | CM_WORD | ((uint16_t)g_plain_v[r]<<9));
    }
    for (uint32_t c=0;c<65536;c++) assert(c_get((wchar_t)c)==reference[c]);
    /* Every UTF-16 code unit: letters and Telex commands only. */
    for (uint32_t c = 0; c < 65536; c++) {
        bool word = (reference[c] & CM_WORD) != 0;
        assert(ime_is_word_char((wchar_t)c) == word);
        uint8_t expected = 0;
        switch (c | 32u) {
            case 's': expected = 2; break; case 'f': expected = 3; break;
            case 'r': expected = 4; break; case 'x': expected = 5; break;
            case 'j': expected = 6; break; case 'z': expected = 1; break;
            case 'a': case 'e': case 'o': expected = 0x10; break;
            case 'w': expected = 0x20; break; case 'd': expected = 0x30; break;
        }
        assert(key_command((wchar_t)c) == expected);
    }
    puts("65536 character metadata checks and 65536 word/command checks passed");
    return 0;
}
