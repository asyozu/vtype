/* Portable engine tests; no Windows hooks or external dependencies.
 * Including the implementation also lets us check the private history invariant. */
#include <assert.h>
#include <stdio.h>
#include <wchar.h>
#include "../src/engine.c"

static wchar_t text[8192];
static size_t text_len;
static unsigned checks;

bool ime_send_replace(size_t backspaces, const wchar_t *str, size_t len) {
    assert(backspaces <= text_len);
    assert(backspaces <= MAX_BACKSPACES && len <= MAX_REPLACE_CHARS);
    text_len -= backspaces;
    assert(text_len + len < sizeof(text) / sizeof(text[0]));
    for (size_t i = 0; i < len; i++) text[text_len++] = str[i];
    text[text_len] = 0;
    return true;
}

static void check_history(void) {
    assert(g_hist_len <= text_len);
    assert(ime_has_context() == (g_hist_len != 0));
    if (!g_hist_len) assert(!g_cur.len && g_cur.is_vn && !g_pending_post_coda_key && !g_raw_order && !g_key_order);
    for (size_t i = 0; i < g_hist_len; i++)
        assert(hist_ptr(i)->ch == text[text_len - g_hist_len + i]);
    assert(g_cur.len <= g_hist_len);
    for (size_t i = 0; i < g_cur.len; i++) {
        assert(g_cur.buf[i] == text[text_len - g_cur.len + i]);
        assert(g_cur.ent[i].ch == g_cur.buf[i]);
        assert(g_cur.ent[i].rlen < MAX_RAW_KEYS || g_maybe_full_raw);
    }
    if (g_cur.is_vn && !g_pending_post_coda_key) {
        unsigned vc = 0;
        for (size_t i = 0; i < g_cur.len; i++) vc += is_vowel(g_cur.buf[i]);
        assert(g_cur.vc == vc);
    }
    if (text_len == 0) assert(g_hist_len == 0 && g_cur.len == 0 && g_cur.is_vn);
    checks++;
}

static void reset(void) {
    ime_reset();
    text[0] = 0;
    text_len = 0;
}

static void key(wchar_t ch) {
    if (ch == L'\b') {
        ime_backspace(false);
        if (text_len) text[--text_len] = 0;
    } else if (!ime_is_word_char(ch)) {
        ime_finish_word(ch);
        ime_send_replace(0, &ch, 1);
    } else {
        wchar_t out[MAX_REPLACE_CHARS];
        size_t len = 0;
        intptr_t back = ime_process(ch, out, &len);
        if (back < 0) ime_send_replace(0, &ch, 1);
        else ime_send_replace((size_t)back, out, len);
    }
    check_history();
}

static void type(const wchar_t *s) {
    while (*s) key(*s++);
}

static void expect(const wchar_t *want) {
    if (wcscmp(text, want)) {
        fwprintf(stderr, L"Expected [%ls], got [%ls]\n", want, text);
        assert(0);
    }
}

static void test(const wchar_t *keys, const wchar_t *want) {
    reset();
    type(keys);
    expect(want);
}

static void erase_and_retype(const wchar_t *keys) {
    reset();
    type(keys);
    while (text_len) key(L'\b');
    assert(!g_pending_post_coda_key && g_raw_order == 0);
    type(L"tieengs Vieetj");
    expect(L"tiếng Việt");
}

static uint32_t rng = 0x927a1234u;
static uint32_t random32(void) {
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return rng;
}

int main(void) {
    ime_init();
    test(L"giaotr", L"giaotr");
    test(L"giaotrinh", L"giaotrinh");
    test(L"giaotrinh.txt", L"giaotrinh.txt");
    test(L"giaotrinh ", L"giaotrinh ");
    test(L"GIAOTRINH", L"GIAOTRINH");
    test(L"giasotrinh ", L"giasotrinh ");
    test(L"giaosotrinh ", L"giaosotrinh ");
    test(L"giaor ", L"giảo ");
    test(L"giaos ", L"giáo ");
    test(L"giaot\b r", L"giao r");
    test(L"giaot\br ", L"giảo ");
    test(L"matr", L"matr");
    test(L"mats ", L"mát ");
    test(L"matj ", L"mạt ");
    /* Assert the visible result BEFORE the tone key or delimiter.
       A syntactically valid prefix need not be a completed syllable yet. */
    test(L"mata", L"mât");
    key(L's'); expect(L"mất");
    test(L"batw", L"băt");
    key(L's'); expect(L"bắt");
    test(L"tiete", L"tiêt");
    key(L's'); expect(L"tiết");
    test(L"uocw", L"ươc");
    key(L's'); expect(L"ước");
    test(L"MATA", L"MÂT");
    key(L'S'); expect(L"MẤT");
    test(L"mata\bts", L"mất");
    /* Still restore the exact original raw keys at an invalid boundary. */
    test(L"mata ", L"mata ");
    test(L"batw ", L"batw ");
    test(L"tiete ", L"tiete ");
    test(L"uocw ", L"uocw ");
    test(L"matas ", L"mất ");
    test(L"batws ", L"bắt ");
    test(L"mataq ", L"mataq ");
    test(L"tieengs Vieetj ", L"tiếng Việt ");
    test(L"tienges ", L"tiếng ");
    test(L"tiengse ", L"tiếng ");
    test(L"tuansa ", L"tuấn ");
    test(L"thuowngr ", L"thưởng ");
    test(L"xin chaof ", L"xin chào ");
    test(L"nghieeng ", L"nghiêng ");
    test(L"quyeenf ", L"quyền ");
    test(L"aaa ass ddd ww ", L"aa as dd w ");
    test(L"tiengs ", L"tiengs ");
    test(L"1234567890", L"1234567890");
    test(L"a1 a2 a3 a4 a5 a6 a7 a8 d9 a0", L"a1 a2 a3 a4 a5 a6 a7 a8 d9 a0");
    test(L"tie6ng1 Vie6t5", L"tie6ng1 Vie6t5");
    test(L"tieengs123 Vieetj456", L"tiếng123 Việt456");
    test(L"a1\bs", L"á");
    erase_and_retype(L"asfrxj sfrxj asfrxjfsr");
    erase_and_retype(L"giaotrinh");
    erase_and_retype(L"matas");
    erase_and_retype(L"batws");
    erase_and_retype(L"tiengse ");
    erase_and_retype(L"caosrikhgdhaeuoefertgdgkdepzswxirahiu ");
    erase_and_retype(L"giasotrinh.txt aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");

    /* Ctrl+Backspace / Shift+Backspace: applications can erase different
       ranges, so reset all context instead of predicting their boundaries. */
    reset();
    type(L"old.input_name");
    ime_backspace(true);
    text[0] = 0; text_len = 0;
    check_history();
    type(L"tieengs"); expect(L"tiếng");
    /* Same input cleared by mouse, selection, or Enter: simulate hook reset. */
    ime_reset(); text[0] = 0; text_len = 0;
    type(L"Vieetj"); expect(L"Việt");

    /* Deterministic stress: mixed key entry, punctuation and repeated deletion.
       Verify the rendered string/history invariant after EVERY keystroke. */
    const wchar_t alphabet[] = L"aaeeeooouuiiwwddsrfxjznmctphgk0123456789 .-\b\b\b";
    for (unsigned i = 0; i < 10000; i++) {
        reset();
        unsigned n = 1 + random32() % 160;
        for (unsigned j = 0; j < n; j++)
            key(alphabet[random32() % (sizeof(alphabet) / sizeof(alphabet[0]) - 1)]);
        while (text_len) key(L'\b');
        type(L"tieengs");
        expect(L"tiếng");
    }
    printf("PASS: %u keystroke/history checks (Telex)\n", checks);
    return 0;
}
