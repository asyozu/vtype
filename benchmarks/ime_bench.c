/* Portable CPU benchmark. No real Windows API calls; only measures the IME.
 * Build both engines using the same compiler and flags for comparison. */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <inttypes.h>
#ifndef IME_SOURCE
#define IME_SOURCE "../src/engine.c"
#endif
#include IME_SOURCE

static uint64_t checksum, keys;
bool ime_send_replace(size_t backspaces, const wchar_t *str, size_t len) {
    checksum += backspaces + len;
    if (len) checksum += (uint32_t)str[0];
    return true;
}
static void type(const wchar_t *s) {
    for (; *s; s++) {
        wchar_t c = *s;
        if (c == L'\b') ime_backspace(false);
        else if (!ime_is_word_char(c)) ime_finish_word(c);
        else {
            wchar_t out[MAX_REPLACE_CHARS];
            size_t n = 0;
            intptr_t back = ime_process(c, out, &n);
            checksum += (uint64_t)(back + 1) + n;
            if (n) checksum += (uint32_t)out[0];
        }
        keys++;
    }
}
static const wchar_t *telex[] = {
    L"Tooi ddang gox tieengs Vieetj vaf muoons vieets moojt ddoanj vaawn banr. ",
    L"xin chaof caasc banj, hoom nay troiwf ddejp. Vieejc hocj taapj raaats quan trongj. ",
    L"giaotrinh.txt src/main.c document README.md vietnamese filename keyboard 1234567890 ",
    L"matr mats matj matas batws tienges tiengse tuansa thuowngr quyeenf nghieengs ",
    L"tiengse\b\b\b\b\b\b\b\b Vieetj\b\b\b\b\b\b tieengs ",
    L"abcdefghijklmnopqrstuvwxyz0123456789 abcdefghijklmnopqrstuvwxyz \b\b\b\b\b\b ",
};
int main(int argc, char **argv) {
    unsigned repeats = argc > 1 ? (unsigned)strtoul(argv[1],0,10) : 30000;
    ime_init();
    for (size_t w = 0; w < sizeof(telex)/sizeof(*telex); w++) {
        keys = checksum = 0;
        clock_t start = clock();
        for (unsigned j = 0; j < repeats; j++) {
            ime_reset(); type(telex[w]);
        }
        double sec = (double)(clock() - start) / CLOCKS_PER_SEC;
        printf("%zu, %" PRIu64 ", %.3f, %.3f, %" PRIu64 "\n", w, keys, sec, sec * 1e9 / (double)keys, checksum);
    }
    return 0;
}
