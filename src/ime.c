#include "ime.h"

#define CM_VOWEL_MASK  0x000Fu
#define CM_UPPER       0x0080u
#define CM_WORD        0x0100u
#define CM_ROW(m)      ((int)((m) & CM_VOWEL_MASK) - 1)
#define CM_TONE(m)     ((int)(((m) >> 4) & 7))
#define CM_UP(m)       ((int)(((m) >> 7) & 1))
#define CM_PLAIN(m)    ((wchar_t)((m) >> 9))
#define BIT192_HAS(a, i) (((a)[(i) >> 6] >> ((i) & 63)) & 1ULL)
#define V_MAKE(r, t, u) (g_vtbl[(r)][(t)][(u)])

static const wchar_t g_vtbl[12][6][2] = {
    { {L'a',L'A'}, {L'á',L'Á'}, {L'à',L'À'}, {L'ả',L'Ả'}, {L'ã',L'Ã'}, {L'ạ',L'Ạ'} }, /* 0: a */
    { {L'ă',L'Ă'}, {L'ắ',L'Ắ'}, {L'ằ',L'Ằ'}, {L'ẳ',L'Ẳ'}, {L'ẵ',L'Ẵ'}, {L'ặ',L'Ặ'} }, /* 1: ă */
    { {L'â',L'Â'}, {L'ấ',L'Ấ'}, {L'ầ',L'Ầ'}, {L'ẩ',L'Ẩ'}, {L'ẫ',L'Ẫ'}, {L'ậ',L'Ậ'} }, /* 2: â */
    { {L'e',L'E'}, {L'é',L'É'}, {L'è',L'È'}, {L'ẻ',L'Ẻ'}, {L'ẽ',L'Ẽ'}, {L'ẹ',L'Ẹ'} }, /* 3: e */
    { {L'ê',L'Ê'}, {L'ế',L'Ế'}, {L'ề',L'Ề'}, {L'ể',L'Ể'}, {L'ễ',L'Ễ'}, {L'ệ',L'Ệ'} }, /* 4: ê */
    { {L'i',L'I'}, {L'í',L'Í'}, {L'ì',L'Ì'}, {L'ỉ',L'Ỉ'}, {L'ĩ',L'Ĩ'}, {L'ị',L'Ị'} }, /* 5: i */
    { {L'o',L'O'}, {L'ó',L'Ó'}, {L'ò',L'Ò'}, {L'ỏ',L'Ỏ'}, {L'õ',L'Õ'}, {L'ọ',L'Ọ'} }, /* 6: o */
    { {L'ô',L'Ô'}, {L'ố',L'Ố'}, {L'ồ',L'Ồ'}, {L'ổ',L'Ổ'}, {L'ỗ',L'Ỗ'}, {L'ộ',L'Ộ'} }, /* 7: ô */
    { {L'ơ',L'Ơ'}, {L'ớ',L'Ớ'}, {L'ờ',L'Ờ'}, {L'ở',L'Ở'}, {L'ỡ',L'Ỡ'}, {L'ợ',L'Ợ'} }, /* 8: ơ */
    { {L'u',L'U'}, {L'ú',L'Ú'}, {L'ù',L'Ù'}, {L'ủ',L'Ủ'}, {L'ũ',L'Ũ'}, {L'ụ',L'Ụ'} }, /* 9: u */
    { {L'ư',L'Ư'}, {L'ứ',L'Ứ'}, {L'ừ',L'Ừ'}, {L'ử',L'Ử'}, {L'ữ',L'Ữ'}, {L'ự',L'Ự'} }, /* 10: ư */
    { {L'y',L'Y'}, {L'ý',L'Ý'}, {L'ỳ',L'Ỳ'}, {L'ỷ',L'Ỷ'}, {L'ỹ',L'Ỹ'}, {L'ỵ',L'Ỵ'} }, /* 11: y */
};
static const wchar_t g_plain_v[12] = { L'a',L'a',L'a',L'e',L'e',L'i',L'o',L'o',L'o',L'u',L'u',L'y' };

static uint16_t g_cmap_ascii[128];
static uint16_t g_cmap_lo[0x01B1 - 0x00C0];
static uint16_t g_cmap_hi[0x1EFA - 0x1EA0];
static bool     g_is_telex = true;

typedef struct {
    wchar_t ch, raw[3];
    uint8_t rlen;
} HistEntry;

static struct {
    wchar_t   buf[MAX_WORD];
    HistEntry ent[MAX_WORD];
    size_t    len;
    bool      is_vn;
} g_cur;

static HistEntry g_hist[MAX_HIST];
static size_t    g_hist_head = 0, g_hist_len = 0;
static bool      g_pending_post_coda_key;

void ime_init(void) {
    for (wchar_t c = L'a'; c <= L'z'; c++) {
        g_cmap_ascii[c]      = (uint16_t)(CM_WORD | ((uint16_t)c << 9));
        g_cmap_ascii[c - 32] = (uint16_t)(CM_WORD | CM_UPPER | ((uint16_t)c << 9));
    }
    g_cmap_lo[L'đ' - 0x00C0] = (uint16_t)(CM_WORD | ((uint16_t)L'd' << 9));
    g_cmap_lo[L'Đ' - 0x00C0] = (uint16_t)(CM_WORD | CM_UPPER | ((uint16_t)L'd' << 9));
    for (size_t r = 0; r < 12; r++)
        for (size_t t = 0; t < 6; t++)
            for (size_t u = 0; u < 2; u++) {
                wchar_t c = g_vtbl[r][t][u];
                uint16_t val = (uint16_t)((r + 1) | (t << 4) | (u ? CM_UPPER : 0) | CM_WORD | ((uint16_t)g_plain_v[r] << 9));
                if (c < 128) g_cmap_ascii[c] = val;
                else if (c >= 0x00C0 && c < 0x01B1) g_cmap_lo[c - 0x00C0] = val;
                else if (c >= 0x1EA0 && c < 0x1EFA) g_cmap_hi[c - 0x1EA0] = val;
            }
    ime_reset();
}

void ime_set_telex(bool is_telex) { g_is_telex = is_telex; }
bool ime_get_telex(void)          { return g_is_telex; }

static inline uint16_t c_get(wchar_t c) {
    if (c < 128) return g_cmap_ascii[c];
    if (c >= 0x00C0 && c < 0x01B1) return g_cmap_lo[c - 0x00C0];
    if (c >= 0x1EA0 && c < 0x1EFA) return g_cmap_hi[c - 0x1EA0];
    return 0;
}

static inline bool is_vowel(wchar_t c)   { return (c_get(c) & CM_VOWEL_MASK) != 0; }
static inline bool is_upper(wchar_t c)   { return (c_get(c) & CM_UPPER) != 0; }
static inline wchar_t strip_all(wchar_t c) { return CM_PLAIN(c_get(c)); }
static inline wchar_t to_lower(wchar_t c) {
    uint16_t m = c_get(c);
    if (!(m & CM_UPPER)) return c;
    return (m & CM_VOWEL_MASK) ? V_MAKE(CM_ROW(m), CM_TONE(m), 0) : (c <= L'Z' ? c + 32 : L'đ');
}

bool ime_is_word_char(wchar_t c) {
    return (c_get(c) & CM_WORD) != 0 || (!g_is_telex && c >= L'0' && c <= L'9');
}

static bool is_valid_vn(const wchar_t *buf, size_t len, bool complete) {
    if (len == 0) return true;
    size_t i = 0;
    while (i < len && !is_vowel(buf[i])) i++;
    size_t init_len = i;
    if (init_len > 3) return false;
    if (init_len >= 1) {
        wchar_t c0 = strip_all(buf[0]);
        if (init_len == 1) {
            if (c0 < L'a' || c0 > L'z' || !(0x00AFBCCE & (1u << (c0 - L'a')))) return false;
            if (len > 1 && c0 == L'q' && strip_all(buf[1]) != L'u') return false;
            if (complete && c0 == L'q' && len <= 2) return false;
        } else if (init_len == 2) {
            switch ((uint16_t)((c0 << 8) | strip_all(buf[1]))) {
                case 0x6368: case 0x6768: case 0x6B68: case 0x6E67:
                case 0x6E68: case 0x7068: case 0x7468: case 0x7472: break;
                default: return false;
            }
        } else if (!(c0 == L'n' && strip_all(buf[1]) == L'g' && strip_all(buf[2]) == L'h')) return false;
    }
    if (i == len) return !complete;

    size_t v_start = i;
    while (i < len && is_vowel(buf[i])) i++;
    size_t v_len = i - v_start, f_start = i;
    if (v_len > 3) return false;
    while (i < len && !is_vowel(buf[i])) i++;
    if (i < len) return false;

    size_t f_len = len - f_start;
    int tone = 0;
    for (size_t k = v_start; k < f_start; k++) {
        int t = CM_TONE(c_get(buf[k]));
        if (t) tone = t;
    }
    if (f_len == 1) {
        wchar_t f0 = to_lower(buf[f_start]);
        if (f0 < L'a' || f0 > L'z' || !(0x0008B004 & (1u << (f0 - L'a')))) return false;
        if (complete && (f0 == L'c' || f0 == L'p' || f0 == L't') && tone != 1 && tone != 5) return false;
    } else if (f_len == 2) {
        uint16_t pair = (uint16_t)((to_lower(buf[f_start]) << 8) | to_lower(buf[f_start + 1]));
        if (pair != 0x6368 && pair != 0x6E67 && pair != 0x6E68) return false;
        if (complete && pair == 0x6368 && tone != 1 && tone != 5) return false;
    } else if (f_len > 2) return false;

    bool has_qu = false;
    if (init_len == 1 && v_len >= 2) {
        wchar_t c0 = strip_all(buf[0]);
        if (c0 == L'q' && strip_all(buf[v_start]) == L'u') { has_qu = true; v_start++; v_len--; }
        else if (c0 == L'g' && strip_all(buf[v_start]) == L'i' && strip_all(buf[v_start + 1]) != L'i') {
            v_start++; v_len--;
        }
    }

    int r0 = CM_ROW(c_get(buf[v_start]));
    if (v_len == 1) return !(complete && (r0 == 1 || r0 == 2) && f_len == 0);

    int r1 = CM_ROW(c_get(buf[v_start + 1]));
    if (v_len == 2) {
        uint8_t p2 = (uint8_t)((r0 << 4) | r1);
        if (has_qu && p2 == 0xB9) return f_len == 0;
        static const uint64_t mid2[3]   = { 0x0200000000000000ULL, 0x0000000000080000ULL, 0x0008004002480000ULL };
        static const uint64_t mustf2[3] = { 0ULL, 0x0000000200100000ULL, 0x0010010000840000ULL };
        static const uint64_t optf2[3]  = { 0ULL, 0x0000004900000000ULL, 0x0000000008100000ULL };
        static const uint64_t valid2[3] = { 0x00400A0000000A60ULL, 0x0020006B02110200ULL, 0x0010032109B50020ULL };
        if (!complete && BIT192_HAS(mid2, p2)) return true;
        if (!BIT192_HAS(valid2, p2)) return false;
        if (!complete) return true;
        if (f_len == 0 && BIT192_HAS(mustf2, p2)) return false;
        return f_len == 0 || BIT192_HAS(mustf2, p2) || BIT192_HAS(optf2, p2);
    }

    uint16_t p3 = (uint16_t)((r0 << 8) | (r1 << 4) | CM_ROW(c_get(buf[v_start + 2])));
    if (!complete) {
        switch (p3) { case 0x539: case 0x965: case 0x969: case 0x9B3: case 0xB39: return true; }
    }
    switch (p3) {
        case 0x549: case 0x605: case 0x606: case 0x60B: case 0x636:
        case 0x905: case 0x90B: case 0x92B: case 0x975: case 0x9B0:
        case 0x9B4: case 0x9B9: case 0xA85: case 0xA89: case 0xB49: break;
        default: return false;
    }
    return !complete || ((p3 == 0x9B4) ? f_len > 0 : f_len == 0);
}

static inline HistEntry *hist_ptr(size_t idx) { return &g_hist[(g_hist_head + idx) & (MAX_HIST - 1)]; }
static inline void hist_push(HistEntry e) {
    if (g_hist_len < MAX_HIST) g_hist[(g_hist_head + g_hist_len++) & (MAX_HIST - 1)] = e;
    else { g_hist[g_hist_head] = e; g_hist_head = (g_hist_head + 1) & (MAX_HIST - 1); }
}
static inline void set_vrow(size_t idx, int row, wchar_t add_key) {
    uint16_t m = c_get(g_cur.buf[idx]);
    g_cur.buf[idx] = V_MAKE(row, CM_TONE(m), CM_UP(m));
    if (add_key) { if (g_cur.ent[idx].rlen < 3) g_cur.ent[idx].raw[g_cur.ent[idx].rlen++] = add_key; }
    else if (g_cur.ent[idx].rlen > 1) g_cur.ent[idx].rlen--;
}

static void sync_cur_from_hist(void) {
    size_t start = g_hist_len;
    while (start > 0 && ime_is_word_char(hist_ptr(start - 1)->ch)) start--;
    size_t len = g_hist_len - start;
    if (len >= MAX_WORD) { g_cur.len = 0; g_cur.is_vn = false; return; }
    bool locked_en = false;
    for (size_t i = 0; i < len; i++) {
        g_cur.ent[i] = *hist_ptr(start + i);
        g_cur.buf[i] = g_cur.ent[i].ch;
        if (g_cur.ent[i].rlen == 0) locked_en = true;
    }
    g_cur.len = len;
    g_cur.is_vn = !locked_en && is_valid_vn(g_cur.buf, len, false);
}

void ime_reset(void) {
    g_cur.len = 0;
    g_cur.is_vn = true;
    g_hist_head = g_hist_len = 0;
    g_pending_post_coda_key = false;
}

void ime_backspace(bool ctrl_held) {
    g_pending_post_coda_key = false;
    if (ctrl_held) {
        while (g_hist_len > 0 && !ime_is_word_char(hist_ptr(g_hist_len - 1)->ch)) g_hist_len--;
        while (g_hist_len > 0 &&  ime_is_word_char(hist_ptr(g_hist_len - 1)->ch)) g_hist_len--;
    } else if (g_hist_len > 0) {
        g_hist_len--;
    }
    sync_cur_from_hist();
}

static intptr_t find_tone_pos(const wchar_t *buf, size_t len) {
    size_t vp[8], vc = 0, mp[8], mc = 0;
    for (size_t i = 0; i < len && vc < 8; i++) {
        if (i == 1 && vc == 0 && len > 2 && is_vowel(buf[2])) {
            wchar_t c0 = to_lower(buf[0]), c1 = to_lower(buf[1]);
            if ((c0 == L'g' && c1 == L'i') || (c0 == L'q' && c1 == L'u')) continue;
        }
        uint16_t m = c_get(buf[i]);
        if (m & CM_VOWEL_MASK) {
            vp[vc++] = i;
            if ((1u << CM_ROW(m)) & 0x596) mp[mc++] = i;
        }
    }
    if (vc == 0) return -1;
    if (mc >= 1) return (intptr_t)mp[mc == 1 ? 0 : 1];
    if (vc == 2) {
        int r0 = CM_ROW(c_get(buf[vp[0]])), r1 = CM_ROW(c_get(buf[vp[1]]));
        if (r0 == 9 && r1 == 8) return (intptr_t)vp[1];
        return (intptr_t)((vp[1] < len - 1) ? vp[1] : vp[0]);
    }
    return (intptr_t)vp[vc == 3 ? 1 : 0];
}

static void sync_vowels(int set_tone, wchar_t tone_key) {
    int tone = set_tone;
    uint16_t m0 = g_cur.len ? c_get(g_cur.buf[0]) : 0;
    for (size_t i = 0; i < g_cur.len; i++) {
        uint16_t m1 = 0;
        if (i + 1 < g_cur.len) {
            m1 = c_get(g_cur.buf[i + 1]);
            if ((m0 & CM_VOWEL_MASK) && (m1 & CM_VOWEL_MASK)) {
                int r0 = CM_ROW(m0), r1 = CM_ROW(m1);
                if (r0 == 10 && (r1 == 6 || r1 == 7)) {
                    g_cur.buf[i + 1] = V_MAKE(8, CM_TONE(m1), CM_UP(m1));
                    m1 = c_get(g_cur.buf[i + 1]);
                } else if (r0 == 9 && r1 == 8 && i + 2 < g_cur.len &&
                           !(i > 0 && strip_all(g_cur.buf[i - 1]) == L'q')) {
                    g_cur.buf[i] = V_MAKE(10, CM_TONE(m0), CM_UP(m0));
                    m0 = c_get(g_cur.buf[i]);
                }
            }
        }

        if (m0 & CM_VOWEL_MASK) {
            int t = CM_TONE(m0);
            if (t) {
                if (tone < 0) tone = t;
                g_cur.buf[i] = V_MAKE(CM_ROW(m0), 0, CM_UP(m0));
            }
        }

        if (i + 1 < g_cur.len) m0 = m1;
    }
    if (tone > 0) {
        intptr_t pos = find_tone_pos(g_cur.buf, g_cur.len);
        if (pos >= 0) {
            uint16_t m = c_get(g_cur.buf[pos]);
            g_cur.buf[pos] = V_MAKE(CM_ROW(m), tone, CM_UP(m));
            if (tone_key && g_cur.ent[pos].rlen < 3) g_cur.ent[pos].raw[g_cur.ent[pos].rlen++] = tone_key;
        }
    }
}

static int modified_vowel_row(int mod, int row) {
    if ((mod & 1) && (row == 0 || row == 1 || row == 3 || row == 6 || row == 8))
        return row <= 1 ? 2 : (row == 3 ? 4 : 7);
    if ((mod & 2) && (row == 6 || row == 7 || row == 9))
        return row == 9 ? 10 : 8;
    if ((mod & 4) && (row == 0 || row == 2)) return 1;
    return -1;
}

static int original_vowel_row(int mod, int row) {
    if (((mod & 1) && (row == 2 || row == 4 || row == 7)) ||
        ((mod & 2) && (row == 8 || row == 10)) ||
        ((mod & 4) && row == 1)) {
        if (row == 2 || row == 1) return 0;
        if (row == 4) return 3;
        if (row == 7 || row == 8) return 6;
        return 9;
    }
    return -1;
}

static bool is_post_coda_modifier(const wchar_t *buf, size_t len, int mod, wchar_t target) {
    if (mod != 1 && mod != 2 && mod != 4 && mod != 6) return false;
    if (len == 0 || is_vowel(buf[len - 1]) || !is_valid_vn(buf, len, false)) return false;

    for (size_t i = 0; i < len; i++) {
        uint16_t m = c_get(buf[i]);
        if (!(m & CM_VOWEL_MASK)) continue;
        if (mod == 1 && target) {
            if (g_plain_v[CM_ROW(m)] == target) return true;
        } else if (modified_vowel_row(mod, CM_ROW(m)) >= 0) {
            return true;
        }
    }
    return false;
}

static int tone_command(wchar_t ch) {
    if (g_is_telex) {
        switch (to_lower(ch)) {
            case L's': return 1; case L'f': return 2; case L'r': return 3;
            case L'x': return 4; case L'j': return 5; case L'z': return 0;
        }
    } else if (ch >= L'1' && ch <= L'5') {
        return ch - L'0';
    } else if (ch == L'0') {
        return 0;
    }
    return -1;
}

static bool pending_key_can_be_tone(wchar_t ch) {
    int tone_cmd = tone_command(ch);
    if (tone_cmd < 0 || g_cur.len <= 1) return false;
    size_t len = g_cur.len - 1;
    int current_tone = 0;
    for (size_t i = 0; i < len; i++) {
        uint16_t m = c_get(g_cur.buf[i]);
        if (m & CM_VOWEL_MASK && CM_TONE(m)) current_tone = CM_TONE(m);
    }
    if (tone_cmd == 0) return current_tone > 0;
    return current_tone != tone_cmd && is_valid_vn(g_cur.buf, len, false);
}

static bool apply_mod(int mod, wchar_t target, wchar_t key, bool allow_incomplete_after_coda) {
    wchar_t bak_buf[MAX_WORD];
    HistEntry bak_ent[MAX_WORD];
    bool backed_up = false;
    bool complete = !allow_incomplete_after_coda &&
                    is_post_coda_modifier(g_cur.buf, g_cur.len, mod, target);

    for (size_t i = g_cur.len; i-- > 0; ) {
        uint16_t m = c_get(g_cur.buf[i]);
        if (!(m & CM_VOWEL_MASK)) continue;
        int r = CM_ROW(m);
        if (target && g_plain_v[r] != target) continue;

        if ((mod & 2) && r == 8 && i > 0 &&
            CM_ROW(c_get(g_cur.buf[i - 1])) == 10 &&
            g_cur.ent[i].rlen == 1 && to_lower(g_cur.ent[i].raw[0]) == L'o') {
            if (g_cur.ent[i].rlen < 3) g_cur.ent[i].raw[g_cur.ent[i].rlen++] = key;
            return true;
        }

        int original_row = original_vowel_row(mod, r);
        if (original_row >= 0) {
            if (r == 10 && g_cur.ent[i].rlen == 1 &&
                to_lower(g_cur.ent[i].raw[0]) == L'w') {
                g_cur.buf[i] = (m & CM_UPPER) ? L'W' : L'w';
                g_cur.is_vn = false;
                return true;
            }
            set_vrow(i, original_row, 0);
            if ((r == 7 || r == 8) && i > 0 && CM_ROW(c_get(g_cur.buf[i - 1])) == 10) set_vrow(i - 1, 9, 0);
            if (r == 10 && i + 1 < g_cur.len && CM_ROW(c_get(g_cur.buf[i + 1])) == 8) set_vrow(i + 1, 6, 0);
            g_cur.is_vn = false;
            return false;
        }

        int nr = modified_vowel_row(mod, r);
        if (nr < 0) continue;

        if (!backed_up) {
            for (size_t k = 0; k < g_cur.len; k++) {
                bak_buf[k] = g_cur.buf[k];
                bak_ent[k] = g_cur.ent[k];
            }
            backed_up = true;
        }

        set_vrow(i, nr, key);
        if (nr == 8 && i > 0 && i + 1 < g_cur.len &&
            CM_ROW(c_get(g_cur.buf[i - 1])) == 9 &&
            !(i == 2 && strip_all(g_cur.buf[0]) == L'q'))
            set_vrow(i - 1, 10, 0);
        sync_vowels(-1, 0);
        if (CM_ROW(c_get(g_cur.buf[i])) == nr &&
            is_valid_vn(g_cur.buf, g_cur.len, complete)) return true;

        for (size_t k = 0; k < g_cur.len; k++) {
            g_cur.buf[k] = bak_buf[k];
            g_cur.ent[k] = bak_ent[k];
        }
    }
    return false;
}

intptr_t ime_process(wchar_t ch, wchar_t *out, size_t *out_len) {
    bool removed_pending_key = false;
    if (g_pending_post_coda_key) {
        if (pending_key_can_be_tone(ch)) {
            wchar_t pending_ch = g_cur.buf[g_cur.len - 1];
            g_cur.len--;
            if (g_hist_len > 0) g_hist_len--;
            g_cur.is_vn = true;
            removed_pending_key = true;
            int pending_mod = 0;
            wchar_t pending_target = 0;
            if (g_is_telex) {
                wchar_t lc = to_lower(pending_ch);
                if (lc == L'w') pending_mod = 6;
                else if (lc == L'a' || lc == L'e' || lc == L'o') {
                    pending_mod = 1;
                    pending_target = lc;
                }
            } else if (pending_ch == L'6') {
                pending_mod = 1;
            } else if (pending_ch == L'7') {
                pending_mod = 2;
            } else if (pending_ch == L'8') {
                pending_mod = 4;
            }
            if (pending_mod > 0)
                apply_mod(pending_mod, pending_target, pending_ch, true);
        } else {
            g_cur.is_vn = false;
        }
        g_pending_post_coda_key = false;
    }

    if (!g_cur.is_vn || g_cur.len >= MAX_WORD - 1) {
        g_cur.is_vn = false;
        HistEntry e = { ch, {ch, 0, 0}, 1 };
        if (g_cur.len < MAX_WORD - 1) { g_cur.buf[g_cur.len] = ch; g_cur.ent[g_cur.len++] = e; }
        hist_push(e);
        return -1;
    }

    size_t prev = g_cur.len;
    wchar_t lc = to_lower(ch);
    bool handled = false, vowels_changed = false;
    int tone_cmd = tone_command(ch), mod = 0;
    wchar_t target = 0;

    if (g_is_telex) {
        switch (lc) {
            case L'w': mod = 6; break;
            case L'a': case L'e': case L'o': mod = 1; target = lc; break;
            case L'd': mod = 9; break;
        }
    } else {
        if (ch == L'6') mod = 1;
        else if (ch == L'7') mod = 2;
        else if (ch == L'8') mod = 4;
        else if (ch == L'9') mod = 9;
    }

    size_t vc = 0;
    for (size_t i = 0; i < prev && vc < 2; i++) if (is_vowel(g_cur.buf[i])) vc++;
    bool need_diff = (mod > 0 || tone_cmd >= 0 || is_vowel(ch) || vc >= 2);
    wchar_t old_buf[MAX_WORD];
    if (need_diff) {
        for (size_t i = 0; i < prev; i++) old_buf[i] = g_cur.buf[i];
    }

    if (mod == 9) {
        if (g_cur.len > 0 && strip_all(g_cur.buf[0]) == L'd') {
            wchar_t c0 = g_cur.buf[0];
            bool up = is_upper(c0);
            if (c0 == L'đ' || c0 == L'Đ') {
                g_cur.buf[0] = up ? L'D' : L'd';
                if (g_cur.ent[0].rlen > 1) g_cur.ent[0].rlen--;
                g_cur.is_vn = false;
            } else {
                g_cur.buf[0] = up ? L'Đ' : L'đ';
                if (g_cur.ent[0].rlen < 3) g_cur.ent[0].raw[g_cur.ent[0].rlen++] = ch;
                handled = true;
            }
        }
    } else if (mod > 0) {
        bool has_vowel = vc > 0;
        if (mod == 6 && !has_vowel) {
            wchar_t u_ch = is_upper(ch) ? L'Ư' : L'ư';
            g_cur.buf[g_cur.len] = u_ch;
            g_cur.ent[g_cur.len++] = (HistEntry){ u_ch, {ch, 0, 0}, 1 };
            handled = true;
        } else {
            handled = apply_mod(mod, target, ch, false);
        }
        vowels_changed = handled;
    } else if (tone_cmd >= 0) {
        int cur_tone = 0;
        for (size_t i = 0; i < g_cur.len; i++) {
            int t = CM_TONE(c_get(g_cur.buf[i]));
            if (t) cur_tone = t;
        }
        if ((tone_cmd == 0 && cur_tone > 0) || (tone_cmd > 0 && vc > 0 && is_valid_vn(g_cur.buf, g_cur.len, false))) {
            if (tone_cmd == 0 || cur_tone == tone_cmd) {
                sync_vowels(0, 0);
                for (size_t i = 0; i < g_cur.len; i++)
                    if (g_cur.ent[i].rlen > 1 && is_vowel(g_cur.buf[i])) g_cur.ent[i].rlen--;
                if (tone_cmd == 0) handled = true; else g_cur.is_vn = false;
            } else {
                sync_vowels(tone_cmd, ch);
                handled = true;
            }
            vowels_changed = handled;
        }
    }

    if (!handled) {
        g_cur.buf[g_cur.len] = ch;
        g_cur.ent[g_cur.len++] = (HistEntry){ ch, {ch, 0, 0}, 1 };
        if (is_vowel(ch)) vowels_changed = true;
    }
    if (g_cur.is_vn) {
        if (vowels_changed || vc >= 2) sync_vowels(-1, 0);
        if (!is_valid_vn(g_cur.buf, g_cur.len, false)) {
            if (need_diff && is_post_coda_modifier(old_buf, prev, mod, target))
                g_pending_post_coda_key = true;
            else
                g_cur.is_vn = false;
        }
    }

    if (!need_diff) {
        hist_push(g_cur.ent[prev]);
        return -1;
    }

    for (size_t i = 0; i < g_cur.len; i++) g_cur.ent[i].ch = g_cur.buf[i];

    size_t cp = 0;
    while (cp < prev && cp < g_cur.len && old_buf[cp] == g_cur.buf[cp]) cp++;

    if (cp == prev && g_cur.len == prev && g_hist_len >= prev) {
        size_t start = g_hist_len - prev;
        for (size_t i = 0; i < prev; i++) *hist_ptr(start + i) = g_cur.ent[i];
    }

    size_t drop = prev - cp;
    g_hist_len = (g_hist_len >= drop) ? (g_hist_len - drop) : 0;
    for (size_t i = cp; i < g_cur.len; i++) hist_push(g_cur.ent[i]);

    if (cp == prev && g_cur.len == prev + 1 && g_cur.buf[prev] == ch) return -1;

    *out_len = g_cur.len - cp;
    for (size_t i = 0; i < *out_len; i++) out[i] = g_cur.buf[cp + i];
    return (intptr_t)(drop + (removed_pending_key ? 1 : 0));
}

void ime_finish_word(wchar_t delim) {
    g_pending_post_coda_key = false;
    bool uppercase_acronym = false;
    if (g_cur.len == 1 && is_upper(g_cur.buf[0]) && CM_TONE(c_get(g_cur.buf[0])) > 0 &&
        g_cur.ent[0].rlen == 2 && is_upper(g_cur.ent[0].raw[0]) &&
        is_upper(g_cur.ent[0].raw[1]) && g_hist_len > 1) {
        size_t start = g_hist_len;
        while (start > 0 && ime_is_word_char(hist_ptr(start - 1)->ch)) start--;
        uppercase_acronym = start > 0 && hist_ptr(start - 1)->ch == L'/';
    }
    if (g_cur.len > 0 && (!is_valid_vn(g_cur.buf, g_cur.len, true) || uppercase_acronym)) {
        wchar_t raw_buf[MAX_WORD * 3];
        size_t raw_len = 0;
        for (size_t i = 0; i < g_cur.len; i++) {
            if (g_cur.ent[i].rlen == 0) {
                raw_buf[raw_len++] = g_cur.buf[i];
                continue;
            }
            for (size_t j = 0; j < g_cur.ent[i].rlen && raw_len < MAX_WORD * 3; j++)
                raw_buf[raw_len++] = g_cur.ent[i].raw[j];
        }
        size_t cp = 0;
        while (cp < g_cur.len && cp < raw_len && g_cur.buf[cp] == raw_buf[cp]) cp++;
        if ((cp < g_cur.len || g_cur.len != raw_len) && ime_send_replace(g_cur.len - cp, raw_buf + cp, raw_len - cp)) {
            g_hist_len = (g_hist_len >= g_cur.len) ? (g_hist_len - g_cur.len) : 0;
            for (size_t i = 0; i < raw_len; i++) hist_push((HistEntry){ raw_buf[i], {0}, 0 });
        }
    }
    hist_push((HistEntry){ delim, {delim, 0, 0}, 1 });
    g_cur.len = 0;
    g_cur.is_vn = true;
}