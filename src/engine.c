#include "engine.h"
#include "tables.h"

typedef struct {
    uint32_t order[MAX_RAW_KEYS];
    wchar_t ch, raw[MAX_RAW_KEYS];
    uint8_t rlen;
} HistEntry;

static struct {
    wchar_t   buf[MAX_WORD];
    HistEntry ent[MAX_WORD];
    size_t    len;
    bool      is_vn;
    uint8_t   vc; /* exact vowel count for validated, non-pending composition */
    uint32_t  vowels; /* bit i: character i is a vowel; fits existing padding on x64 */
} g_cur;

static HistEntry g_hist[MAX_HIST];
static size_t    g_hist_head = 0, g_hist_len = 0;
static bool      g_pending_post_coda_key;
static uint32_t  g_raw_order, g_key_order;
/* Earliest raw-metadata mutation in the current transaction. Visible
   changes are tracked separately by the common-prefix comparison. */
static size_t    g_dirty_from;
/* A conservative hint: only a full raw entry needs the saturation scan. */
static bool      g_maybe_full_raw;

/* The default portable x86-64 target does not guarantee POPCNT. Avoid
   a compiler-generated libgcc call in zero-CRT builds on older CPUs. */
static inline uint8_t vowel_count(uint32_t mask) {
#if defined(__POPCNT__)
    return (uint8_t)__builtin_popcount(mask);
#else
    uint8_t n = 0;
    for (; mask; mask &= mask - 1) n++;
    return n;
#endif
}

static inline void mark_dirty(size_t idx) {
    if (idx < g_dirty_from) g_dirty_from = idx;
}

/* Only [0, rlen) is live. All entries reside in zero-initialized static
   storage, so no full-entry clear or temporary aggregate is needed. */
static inline void literal_set(HistEntry *e, wchar_t ch, uint32_t order) {
    e->ch = e->raw[0] = ch;
    e->order[0] = order;
    e->rlen = 1;
}

static inline void entry_copy(HistEntry *dst, const HistEntry *src) {
    if (src->rlen == 1) {
        dst->ch = src->ch;
        dst->raw[0] = src->raw[0];
        dst->order[0] = src->order[0];
        dst->rlen = 1;
    } else {
        *dst = *src;
    }
}

static void raw_add(size_t idx, wchar_t key) {
    HistEntry *e = &g_cur.ent[idx];
    if (e->rlen < MAX_RAW_KEYS) {
        mark_dirty(idx);
        e->raw[e->rlen] = key;
        e->order[e->rlen++] = g_key_order;
        if (e->rlen == MAX_RAW_KEYS) g_maybe_full_raw = true;
    }
}

static void raw_remove_at(size_t idx, size_t at) {
    HistEntry *e = &g_cur.ent[idx];
    mark_dirty(idx);
    for (size_t i = at + 1; i < e->rlen; i++) {
        e->raw[i - 1] = e->raw[i];
        e->order[i - 1] = e->order[i];
    }
    e->rlen--;
}


void ime_init(void) { ime_reset(); }

static inline uint16_t c_get(wchar_t c) {
    if ((uint32_t)c < 128u) return g_cmap_ascii[(uint32_t)c];
    if (c >= 0x00C0 && c < 0x01B1) return g_cmap_lo[c - 0x00C0];
    if (c >= 0x1EA0 && c < 0x1EFA) return g_cmap_hi[c - 0x1EA0];
    return 0;
}

static inline bool is_vowel(wchar_t c)   { return (c_get(c) & CM_VOWEL_MASK) != 0; }
static inline bool is_upper(wchar_t c)   { return (c_get(c) & CM_UPPER) != 0; }
static inline wchar_t strip_all(wchar_t c) { return CM_PLAIN(c_get(c)); }
static inline wchar_t to_lower(wchar_t c) {
    if ((uint32_t)c < 128u) return (c >= L'A' && c <= L'Z') ? c + 32 : c;
    uint16_t m = c_get(c);
    if (!(m & CM_UPPER)) return c;
    return (m & CM_VOWEL_MASK) ? V_MAKE(CM_ROW(m), CM_TONE(m), 0) : (c <= L'Z' ? c + 32 : L'đ');
}

bool ime_is_word_char(wchar_t c) {
    uint32_t u = (uint32_t)c;
    if (u < 128u) return ((u | 32u) - 'a') < 26u;
    return (c_get(c) & CM_WORD) != 0;
}

/* Shared nucleus rules: the cached completion path can reuse these without
   rescanning an already accepted onset/coda. */
static inline bool validate_nucleus(wchar_t c0, size_t init_len,
                                    uint16_t m0, uint16_t m1, uint16_t m2,
                                    size_t v_len, size_t f_len, bool complete) {
    bool has_qu = false;
    if (init_len == 1 && v_len >= 2) {
        has_qu = c0 == L'q' && CM_PLAIN(m0) == L'u';
        if (has_qu || (c0 == L'g' && CM_PLAIN(m0) == L'i' && CM_PLAIN(m1) != L'i')) {
            m0 = m1; m1 = m2; v_len--;
        }
    }

    int r0 = CM_ROW(m0);
    if (v_len == 1) return !(complete && (r0 == 1 || r0 == 2) && f_len == 0);

    int r1 = CM_ROW(m1);
    if (v_len == 2) {
        uint8_t p2 = (uint8_t)((r0 << 4) | r1);
        if (has_qu && p2 == 0xB9) return f_len == 0;
        /* Acceptance masks for prefix/open, prefix/closed, complete/open,
           complete/closed. Precombine the previous rule masks, not rules. */
        static const uint64_t accept2[4][3] = {
            { 0x02400A0000000A60ULL, 0x0020006B02190200ULL, 0x001803610BFD0020ULL },
            { 0x0000000000000000ULL, 0x0000004B00180000ULL, 0x0018014109DD0000ULL },
            { 0x00400A0000000A60ULL, 0x0020006902010200ULL, 0x0000022109310020ULL },
            { 0x0000000000000000ULL, 0x0000004B00100000ULL, 0x0010010008940000ULL },
        };
        return BIT192_HAS(accept2[(complete ? 2 : 0) + (f_len != 0)], p2) != 0;
    }

    uint16_t p3 = (uint16_t)((r0 << 8) | (r1 << 4) | CM_ROW(m2));
    if (!complete) {
        if (f_len > 0) return p3 == 0x9B3 || p3 == 0x9B4;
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

static inline bool validate_vn(const wchar_t *buf, size_t len, bool complete, uint32_t *vowels_out) {
    if (vowels_out) *vowels_out = 0;
    if (len == 0) return true;
    /* At most 3 onset + 3 nucleus + 2 coda characters. */
    if (len > MAX_VN_PREFIX) return false;
    size_t i = 0;
    uint16_t first = c_get(buf[0]), m0 = first;
    wchar_t c0 = CM_PLAIN(first);
    while (!(m0 & CM_VOWEL_MASK) && ++i < len) m0 = c_get(buf[i]);
    size_t init_len = i;
    if (init_len > 3) return false;
    if (init_len >= 1) {
        if (init_len == 1) {
            if (c0 < L'a' || c0 > L'z' || !(0x00AFBCCE & (1u << (c0 - L'a')))) return false;
            if (len > 1 && c0 == L'q' && CM_PLAIN(m0) != L'u') return false;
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

    /* Read the at-most-three nucleus metadata values once, and reuse
       them for shape, tone and semivowel checks. */
    size_t v_len = 1, f_start = i + 1;
    uint16_t m1 = 0, m2 = 0;
    if (f_start < len && ((m1 = c_get(buf[f_start])) & CM_VOWEL_MASK)) {
        v_len++; f_start++;
        if (f_start < len && ((m2 = c_get(buf[f_start])) & CM_VOWEL_MASK)) {
            v_len++; f_start++;
            if (f_start < len && is_vowel(buf[f_start])) return false;
        }
    }
    size_t f_len = len - f_start;
    if (vowels_out) *vowels_out = ((1u << v_len) - 1u) << init_len;
    if (f_len > 2) return false;
    int tone = 0;
    if (complete && f_len) {
        tone = CM_TONE(m0);
        if (v_len > 1 && CM_TONE(m1)) tone = CM_TONE(m1);
        if (v_len > 2 && CM_TONE(m2)) tone = CM_TONE(m2);
    }
    if (f_len == 1) {
        wchar_t f0 = to_lower(buf[f_start]);
        if (f0 < L'a' || f0 > L'z' || !(0x0008B004 & (1u << (f0 - L'a')))) return false;
        if (complete && (f0 == L'c' || f0 == L'p' || f0 == L't') && tone != 1 && tone != 5) return false;
    } else if (f_len == 2) {
        if (is_vowel(buf[f_start + 1])) return false;
        uint16_t pair = (uint16_t)((to_lower(buf[f_start]) << 8) | to_lower(buf[f_start + 1]));
        if (pair != 0x6368 && pair != 0x6E67 && pair != 0x6E68) return false;
        if (complete && pair == 0x6368 && tone != 1 && tone != 5) return false;
    }

    return validate_nucleus(c0, init_len, m0, m1, m2, v_len, f_len, complete);
}
/* A validated prefix plus a single ASCII key needs only the new boundary
   checked when no vowel normalization or earlier mutation took place.
   Use the full validator for all other cases (including non-ASCII tails). */
static inline bool validate_simple_append(wchar_t ch) {
    size_t len = g_cur.len;
    if ((uint32_t)ch >= 128u)
        return validate_vn(g_cur.buf, len, false, 0);
    if (len > MAX_VN_PREFIX) return false;
    if (g_cur.vc > 1) {
        /* A previously valid closed nucleus is unaffected by extending its
           one-letter coda. Only the new consonant pair needs validation. */
        unsigned last = 31u - (unsigned)__builtin_clz(g_cur.vowels);
        if (len - last == 3) {
            uint32_t c = (uint32_t)ch | 32u;
            uint32_t prev = (uint32_t)g_cur.buf[len - 2] | 32u;
            return (prev == 'n' && (c == 'g' || c == 'h')) || (prev == 'c' && c == 'h');
        }
        return validate_vn(g_cur.buf, len, false, 0);
    }
    if (!g_cur.vowels) {
        uint32_t c = (uint32_t)ch | 32u;
        uint32_t first = (uint32_t)g_cur.buf[0] | 32u;
        if (len == 2) {
            if (c == 'h') return first == 'c' || first == 'g' || first == 'k' ||
                                  first == 'n' || first == 'p' || first == 't';
            return (first == 'n' && c == 'g') || (first == 't' && c == 'r');
        }
        return len == 3 && c == 'h' && first == 'n' && (g_cur.buf[1] | 32u) == 'g';
    }
    unsigned v = (unsigned)__builtin_ctz(g_cur.vowels);
    size_t coda = len - v - 1;
    if (coda == 0) {
        /* Existing onset is already accepted. Only q requires a specific
           following vowel, and it cannot have a multi-letter onset. */
        return v != 1 || (g_cur.buf[0] | 32u) != L'q' || (ch | 32u) == L'u';
    }
    uint32_t c = (uint32_t)ch | 32u;
    if (coda == 1) return c - 'a' < 26u && (0x0008B004u & (1u << (c - 'a')));
    if (coda != 2) return false;
    uint32_t prev = (uint32_t)g_cur.buf[len - 2] | 32u;
    return (prev == 'n' && (c == 'g' || c == 'h')) || (prev == 'c' && c == 'h');
}

static bool is_valid_vn(const wchar_t *buf, size_t len, bool complete) {
    return validate_vn(buf, len, complete, 0);
}

static inline HistEntry *hist_ptr(size_t idx) { return &g_hist[(g_hist_head + idx) & (MAX_HIST - 1)]; }
static inline HistEntry *hist_next(void) {
    if (g_hist_len < MAX_HIST) return hist_ptr(g_hist_len++);
    HistEntry *e = &g_hist[g_hist_head];
    g_hist_head = (g_hist_head + 1) & (MAX_HIST - 1);
    return e;
}
static inline void hist_push(const HistEntry *e) { entry_copy(hist_next(), e); }
static inline void hist_push_literal(wchar_t ch, uint32_t order) {
    literal_set(hist_next(), ch, order);
}
/* Until commit, the history suffix is an immutable snapshot of the
   pre-key composition, including its raw-key order. Reuse it for rollback. */
static void restore_cur_entries(size_t start, size_t len) {
    for (size_t i = 0; i < len; i++) {
        entry_copy(&g_cur.ent[i], hist_ptr(start + i));
        g_cur.buf[i] = g_cur.ent[i].ch;
    }
}

static inline void set_vrow(size_t idx, int row, wchar_t add_key) {
    uint16_t m = c_get(g_cur.buf[idx]);
    g_cur.buf[idx] = V_MAKE(row, CM_TONE(m), CM_UP(m));
    if (add_key) raw_add(idx, add_key);
}

/* The ring contains only characters that were actually emitted. The
   current composition, when present, is always its contiguous suffix. */
static void sync_cur_from_hist(size_t old_len) {
    size_t start = g_hist_len;
    /* Once the suffix reaches MAX_WORD it cannot be recomposed. No
       need to scan the rest of a long filename after every Backspace. */
    while (start > 0 && g_hist_len - start < MAX_WORD &&
           ime_is_word_char(hist_ptr(start - 1)->ch)) start--;
    size_t len = g_hist_len - start;
    g_raw_order = 0;
    g_maybe_full_raw = false;
    if (len >= MAX_WORD) { g_cur.len = 0; g_cur.is_vn = false; return; }
    /* If deletion leaves exactly the old composition minus its last
       character, the live prefix is already synchronized with the ring. */
    bool reuse = old_len > 0 && len == old_len - 1;
    for (size_t i = 0; i < len; i++) {
        if (!reuse) {
            entry_copy(&g_cur.ent[i], hist_ptr(start + i));
            g_cur.buf[i] = g_cur.ent[i].ch;
        }
        const HistEntry *e = &g_cur.ent[i];
        if (e->rlen == 1) {
            if (e->order[0] > g_raw_order) g_raw_order = e->order[0];
        } else {
            if (e->rlen == MAX_RAW_KEYS) g_maybe_full_raw = true;
            for (size_t j = 0; j < e->rlen; j++)
                if (e->order[j] > g_raw_order) g_raw_order = e->order[j];
        }
    }
    g_cur.len = len;
    g_cur.is_vn = validate_vn(g_cur.buf, len, false, &g_cur.vowels);
    g_cur.vc = vowel_count(g_cur.vowels);
}

void ime_reset(void) {
    g_cur.len = 0;
    g_cur.is_vn = true;
    g_cur.vc = 0;
    g_cur.vowels = 0;
    g_hist_head = g_hist_len = 0;
    g_raw_order = g_key_order = 0;
    g_pending_post_coda_key = false;
    g_maybe_full_raw = false;
}

bool ime_has_context(void) { return g_hist_len != 0; }

void ime_backspace(bool reset_context) {
    /* Applications disagree on Ctrl+Backspace boundaries (paths, URLs,
       selections, etc.). Never guess how much text they deleted. */
    if (reset_context) { ime_reset(); return; }
    g_pending_post_coda_key = false;
    if (g_hist_len > 0) g_hist_len--;
    if (g_hist_len == 0) { ime_reset(); return; }
    sync_cur_from_hist(g_cur.len);
}

static inline bool tone_allowed_coda(const wchar_t *buf, size_t len, int tone) {
    if (tone <= 0 || tone == 1 || tone == 5 || len == 0) return true;
    wchar_t last = to_lower(buf[len - 1]);
    return last != L'c' && last != L'p' && last != L't' &&
           !(last == L'h' && len > 1 && to_lower(buf[len - 2]) == L'c');
}

/* Prefix validity establishes onset, contiguous vowel membership and coda
   spelling. Only completion-specific restrictions remain. Pending keys
   must use the full validator because their visible suffix can be invalid. */
static inline bool validate_complete_cached(const wchar_t *buf, size_t len,
                                            uint32_t vowels) {
    if (!vowels) return len == 0;
    size_t first = (size_t)__builtin_ctz(vowels);
    size_t last = 31u - (unsigned)__builtin_clz(vowels);
    size_t f_len = len - last - 1;
    wchar_t c0 = first == 1 ? strip_all(buf[0]) : 0;
    if (c0 == L'q' && len <= 2) return false;
    uint16_t m0 = c_get(buf[first]);
    if (first == last) {
        int row = CM_ROW(m0);
        return f_len ? (CM_TONE(m0) == 1 || CM_TONE(m0) == 5 ||
                        (tone_allowed_coda(buf, len, 2))) : (row != 1 && row != 2);
    }
    size_t v_len = last - first + 1;
    uint16_t m1 = c_get(buf[first + 1]);
    uint16_t m2 = v_len == 3 ? c_get(buf[last]) : 0;
    if (f_len) {
        int tone = CM_TONE(m2);
        if (!tone) tone = CM_TONE(m1);
        if (!tone) tone = CM_TONE(m0);
        if (tone != 1 && tone != 5 && !tone_allowed_coda(buf, len, 2)) return false;
    }
    return validate_nucleus(c0, first, m0, m1, m2, v_len, f_len, true);
}

static bool can_set_tone(const wchar_t *buf, size_t len, int tone) {
    return tone_allowed_coda(buf, len, tone) && is_valid_vn(buf, len, false);
}

/* Only visit vowel slots. Shape/tone updates preserve vowel membership.
   A singleton never needs the general tone-position search. */
static size_t find_tone_pos(const wchar_t *buf, size_t len, uint32_t vowels) {
    size_t first = 0, second = 0, vc = 0;
    intptr_t preferred = -1;
    int first_row = -1, second_row = -1;
    if ((vowels & 7u) == 6u) {
        wchar_t c0 = to_lower(buf[0]), c1 = to_lower(buf[1]);
        if ((c0 == L'g' && c1 == L'i') || (c0 == L'q' && c1 == L'u'))
            vowels &= ~2u;
    }
    while (vowels && vc < 8) {
        size_t i = (size_t)__builtin_ctz(vowels);
        vowels &= vowels - 1;
        int row = CM_ROW(c_get(buf[i]));
        if (vc == 0) { first = i; first_row = row; }
        else if (vc == 1) { second = i; second_row = row; }
        vc++;
        if ((1u << row) & 0x596) {
            if (preferred >= 0) return i;
            preferred = (intptr_t)i;
        }
    }
    if (preferred >= 0) return (size_t)preferred;
    if (vc == 2) {
        if (first_row == 9 && second_row == 8) return second;
        return second < len - 1 ? second : first;
    }
    return vc == 3 ? second : first;
}

/* Two vowel slots are common in Vietnamese. Keep both metadata values
   in registers and write each final character once, instead of removing
   tones, reading the same characters again, and then restoring the tone. */
static inline bool sync_two_vowels(size_t first, size_t second, int set_tone, wchar_t tone_key) {
    uint16_t m0 = c_get(g_cur.buf[first]), m1 = c_get(g_cur.buf[second]);
    int r0 = CM_ROW(m0), r1 = CM_ROW(m1);
    bool shape_changed = false;
    if (second == first + 1) {
        if (r0 == 10 && (r1 == 6 || r1 == 7)) {
            r1 = 8;
            shape_changed = true;
        } else if (r0 == 9 && r1 == 8 && first + 2 < g_cur.len &&
                   !(first > 0 && strip_all(g_cur.buf[first - 1]) == L'q')) {
            r0 = 10;
            shape_changed = true;
        }
    }
    int old0 = CM_TONE(m0), old1 = CM_TONE(m1);
    int tone = set_tone < 0 ? (old0 ? old0 : old1) : set_tone;
    int t0 = 0, t1 = 0;
    if (tone > 0) {
        bool use_second = false;
        if (first == 1 && second == 2 &&
            ((r0 == 5 && to_lower(g_cur.buf[0]) == L'g') ||
             (r0 == 9 && to_lower(g_cur.buf[0]) == L'q'))) use_second = true;
        else if ((1u << r1) & 0x596u) use_second = true;
        else if (!((1u << r0) & 0x596u))
            use_second = (r0 == 9 && r1 == 8) || second < g_cur.len - 1;
        if (use_second) t1 = tone; else t0 = tone;
        if (tone_key) raw_add(use_second ? second : first, tone_key);
    }
    if (r0 != CM_ROW(m0) || t0 != old0) g_cur.buf[first] = V_MAKE(r0, t0, CM_UP(m0));
    if (r1 != CM_ROW(m1) || t1 != old1) g_cur.buf[second] = V_MAKE(r1, t1, CM_UP(m1));
    return shape_changed;
}

static bool sync_vowels(int set_tone, wchar_t tone_key) {
    uint32_t vowels = g_cur.vowels;
    if (!vowels) return false;
    size_t first = (size_t)__builtin_ctz(vowels);
    if (!(vowels & (vowels - 1))) {
        if (set_tone < 0 && !tone_key) return false;
        uint16_t m = c_get(g_cur.buf[first]);
        int tone = set_tone < 0 ? CM_TONE(m) : set_tone;
        if (tone != CM_TONE(m)) g_cur.buf[first] = V_MAKE(CM_ROW(m), tone, CM_UP(m));
        if (tone > 0 && tone_key) raw_add(first, tone_key);
        return false;
    }

    uint32_t rest = vowels & (vowels - 1);
    if (!(rest & (rest - 1)))
        return sync_two_vowels(first, (size_t)__builtin_ctz(rest), set_tone, tone_key);

    bool shape_changed = false;
    int tone = set_tone;
    uint32_t remaining = vowels;
    while (remaining) {
        size_t i = (size_t)__builtin_ctz(remaining);
        remaining &= remaining - 1;
        uint16_t m0 = c_get(g_cur.buf[i]);
        if (i + 1 < g_cur.len && (remaining & (1u << (i + 1)))) {
            uint16_t m1 = c_get(g_cur.buf[i + 1]);
            int r0 = CM_ROW(m0), r1 = CM_ROW(m1);
            if (r0 == 10 && (r1 == 6 || r1 == 7)) {
                shape_changed = true;
                g_cur.buf[i + 1] = V_MAKE(8, CM_TONE(m1), CM_UP(m1));
            } else if (r0 == 9 && r1 == 8 && i + 2 < g_cur.len &&
                       !(i > 0 && strip_all(g_cur.buf[i - 1]) == L'q')) {
                shape_changed = true;
                g_cur.buf[i] = V_MAKE(10, CM_TONE(m0), CM_UP(m0));
                m0 = (uint16_t)((m0 & ~CM_VOWEL_MASK) | 11u);
            }
        }
        int t = CM_TONE(m0);
        if (t) {
            if (tone < 0) tone = t;
            g_cur.buf[i] = V_MAKE(CM_ROW(m0), 0, CM_UP(m0));
        }
    }
    if (tone > 0) {
        size_t pos = find_tone_pos(g_cur.buf, g_cur.len, vowels);
        uint16_t m = c_get(g_cur.buf[pos]);
        g_cur.buf[pos] = V_MAKE(CM_ROW(m), tone, CM_UP(m));
        if (tone_key) raw_add(pos, tone_key);
    }
    return shape_changed;
}

/* Only two vowel-shape commands exist. A nonnegative row applies a
   shape; -1 means no change, and -(row + 2) means undo that shape.
   Keep both directions in one 24-byte table and one lookup. */
enum { SHAPE_CIRCUMFLEX = 1, SHAPE_W = 2, SHAPE_D = 3 };

static inline int shape_transition(int mod, int row) {
    static const int8_t rows[2][12] = {
        { 2, 2, -2, 4, -5, -1, 7, -8, 7, -1, -1, -1 },
        { 1, -2, 1, -1, -1, -1, 8, 8, -8, 10, -11, -1 },
    };
    return rows[mod - SHAPE_CIRCUMFLEX][row];
}

static inline bool is_shape_modifier(int mod) {
    return mod == SHAPE_CIRCUMFLEX || mod == SHAPE_W;
}

/* Callers supply a validated pre-key composition. Pending recovery
   uses allow_incomplete_after_coda and skips this check entirely. */
static inline bool post_coda_row_matches(int row, int mod, wchar_t target) {
    return mod == SHAPE_CIRCUMFLEX ? g_plain_v[row] == target : shape_transition(mod, row) >= 0;
}

static bool is_post_coda_modifier(const wchar_t *buf, size_t len, uint32_t vowels,
                                  int mod, wchar_t target) {
    if (!is_shape_modifier(mod)) return false;
    if (len == 0 || (vowels & (1u << (len - 1)))) return false;
    for (uint32_t remaining = vowels; remaining; remaining &= remaining - 1) {
        size_t i = (size_t)__builtin_ctz(remaining);
        if (post_coda_row_matches(CM_ROW(c_get(buf[i])), mod, target)) return true;
    }
    return false;
}

/* One classification for shape and tone commands. Zero means literal. */
static inline uint8_t key_command(wchar_t ch) {
    static const uint8_t commands[26] = {
        ['a'-'a'] = SHAPE_CIRCUMFLEX << 4, ['d'-'a'] = SHAPE_D << 4,
        ['e'-'a'] = SHAPE_CIRCUMFLEX << 4, ['o'-'a'] = SHAPE_CIRCUMFLEX << 4,
        ['w'-'a'] = SHAPE_W << 4,
        ['s'-'a'] = 2, ['f'-'a'] = 3, ['r'-'a'] = 4,
        ['x'-'a'] = 5, ['j'-'a'] = 6, ['z'-'a'] = 1,
    };
    uint32_t i = ((uint32_t)ch | 32u) - 'a';
    return i < 26 ? commands[i] : 0;
}

static inline wchar_t shape_target(int mod, wchar_t key) {
    return mod == SHAPE_CIRCUMFLEX ? (wchar_t)((uint32_t)key | 32u) : 0;
}

static inline int tone_command(wchar_t ch) {
    return (key_command(ch) & 15) - 1;
}

static bool pending_key_can_be_tone(wchar_t ch) {
    int tone_cmd = tone_command(ch);
    if (tone_cmd < 0 || g_cur.len <= 1) return false;
    size_t len = g_cur.len - 1;
    int current_tone = 0;
    /* The last visible key is pending, not part of the accepted prefix. */
    for (uint32_t remaining = g_cur.vowels & ((1u << len) - 1u);
         remaining; remaining &= remaining - 1) {
        int tone = CM_TONE(c_get(g_cur.buf[__builtin_ctz(remaining)]));
        if (tone) current_tone = tone;
    }
    if (tone_cmd == 0) return current_tone > 0;
    return current_tone != tone_cmd && can_set_tone(g_cur.buf, len, tone_cmd);
}

/* A successful ordinary modifier has already normalized and validated
   the word. Raw-only/special changes retain the original outer checks. */
typedef enum { MOD_FAILED, MOD_SPECIAL, MOD_PREFIX, MOD_COMPLETE } ModResult;
static ModResult apply_mod(int mod, wchar_t target, wchar_t key, bool allow_incomplete_after_coda,
                      size_t history_start) {
    bool complete = !allow_incomplete_after_coda &&
                    is_post_coda_modifier(g_cur.buf, g_cur.len, g_cur.vowels, mod, target);

    for (uint32_t remaining = g_cur.vowels; remaining;) {
        size_t i = 31u - (unsigned)__builtin_clz(remaining);
        remaining ^= 1u << i;
        uint16_t m = c_get(g_cur.buf[i]);
        int r = CM_ROW(m);
        if (target && g_plain_v[r] != target) continue;

        if (mod == SHAPE_W && r == 8 && i > 0 &&
            CM_ROW(c_get(g_cur.buf[i - 1])) == 10 &&
            g_cur.ent[i].rlen == 1 && to_lower(g_cur.ent[i].raw[0]) == L'o') {
            raw_add(i, key);
            return MOD_SPECIAL;
        }

        int nr = shape_transition(mod, r);
        if (nr < -1) {
            int original_row = -nr - 2;
            if (r == 10 && g_cur.ent[i].rlen == 1 &&
                to_lower(g_cur.ent[i].raw[0]) == L'w') {
                g_cur.buf[i] = (m & CM_UPPER) ? L'W' : L'w';
                g_cur.is_vn = false;
                return MOD_SPECIAL;
            }
            for (size_t j = g_cur.ent[i].rlen; j-- > 1; ) {
                if (is_shape_modifier(key_command(g_cur.ent[i].raw[j]) >> 4)) {
                    raw_remove_at(i, j);
                    break;
                }
            }
            set_vrow(i, original_row, 0);
            if ((r == 7 || r == 8) && i > 0 && CM_ROW(c_get(g_cur.buf[i - 1])) == 10) set_vrow(i - 1, 9, 0);
            if (r == 10 && i + 1 < g_cur.len && CM_ROW(c_get(g_cur.buf[i + 1])) == 8) set_vrow(i + 1, 6, 0);
            g_cur.is_vn = false;
            return MOD_FAILED;
        }

        if (nr < 0) continue;

        g_cur.buf[i] = V_MAKE(nr, CM_TONE(m), CM_UP(m));
        raw_add(i, key);
        if (nr == 8 && i > 0 && i + 1 < g_cur.len &&
            CM_ROW(c_get(g_cur.buf[i - 1])) == 9 &&
            !(i == 2 && strip_all(g_cur.buf[0]) == L'q'))
            set_vrow(i - 1, 10, 0);
        /* An ordinary single-vowel shape change keeps the same plain letter,
           onset, coda and vowel position. Prefix validity is unchanged; for
           complete words only the completion-specific rules need checking. */
        if (!allow_incomplete_after_coda && !(g_cur.vowels & (g_cur.vowels - 1))) {
            if (!complete || validate_complete_cached(g_cur.buf, g_cur.len, g_cur.vowels))
                return complete ? MOD_COMPLETE : MOD_PREFIX;
        } else {
            sync_vowels(-1, 0);
            if (CM_ROW(c_get(g_cur.buf[i])) == nr &&
                is_valid_vn(g_cur.buf, g_cur.len, complete)) return complete ? MOD_COMPLETE : MOD_PREFIX;
        }

        restore_cur_entries(history_start, g_cur.len);
    }
    return MOD_FAILED;
}

/* Collect literal keys in typing order, not vowel/display order.
   A late modifier can belong to a character near the start of a word. */
static size_t collect_raw_reordered(wchar_t *raw) {
    uint32_t orders[MAX_REPLACE_CHARS];
    size_t len = 0;
    for (size_t i = 0; i < g_cur.len; i++) {
        HistEntry *e = &g_cur.ent[i];
        for (size_t j = 0; j < e->rlen; j++) {
            size_t at = len++;
            while (at > 0 && orders[at - 1] > e->order[j]) {
                orders[at] = orders[at - 1];
                raw[at] = raw[at - 1];
                at--;
            }
            orders[at] = e->order[j];
            raw[at] = e->raw[j];
        }
    }
    return len;
}

/* Literal and early-modifier keys usually are already in typing order.
   Only a late modifier can require the stable insertion-sort fallback. */
static size_t collect_raw(wchar_t *raw) {
    size_t len = 0;
    uint32_t last = 0;
    for (size_t i = 0; i < g_cur.len; i++) {
        const HistEntry *e = &g_cur.ent[i];
        for (size_t j = 0; j < e->rlen; j++) {
            uint32_t order = e->order[j];
            if (order < last) return collect_raw_reordered(raw);
            last = order;
            raw[len++] = e->raw[j];
        }
    }
    return len;
}

static void hist_drop(size_t len) {
    g_hist_len = g_hist_len >= len ? g_hist_len - len : 0;
}

static void commit_literal(size_t old_len, const wchar_t *raw, size_t len) {
    hist_drop(old_len);
    g_cur.len = len < MAX_WORD ? len : 0;
    g_cur.is_vn = false;
    g_pending_post_coda_key = false;
    g_maybe_full_raw = false;
    g_raw_order = (uint32_t)len;
    for (size_t i = 0; i < len; i++) {
        hist_push_literal(raw[i], (uint32_t)i + 1);
        if (i < g_cur.len) {
            g_cur.buf[i] = raw[i];
            literal_set(&g_cur.ent[i], raw[i], (uint32_t)i + 1);
        }
    }
}

/* The history suffix stays immutable until the transaction commits. */
static inline size_t history_prefix(size_t start, size_t old_len,
                                    const wchar_t *text, size_t len) {
    size_t cp = 0, n = old_len < len ? old_len : len;
    while (cp < n && hist_ptr(start + cp)->ch == text[cp]) cp++;
    return cp;
}

static inline intptr_t replacement_at(size_t cp, size_t old_len,
                                      const wchar_t *text, size_t len, wchar_t key,
                                      wchar_t *out, size_t *out_len) {
    if (cp == old_len && len == old_len + 1 && text[old_len] == key) return -1;
    *out_len = len - cp;
    for (size_t i = 0; i < *out_len; i++) out[i] = text[cp + i];
    return (intptr_t)(old_len - cp);
}

static intptr_t restore_literal(size_t history_start, size_t old_len,
                               size_t len, wchar_t ch, wchar_t *out, size_t *out_len) {
    /* The caller's output buffer now holds the complete raw reconstruction.
       Commit before compacting it; replacement_at copies forward, so the
       source suffix can safely overlap the destination. */
    size_t cp = history_prefix(history_start, old_len, out, len);
    commit_literal(old_len, out, len);
    return replacement_at(cp, old_len, out, len, ch, out, out_len);
}

/* Rare invalid append: use the old visible history only when a pending
   post-coda modifier might be recognized. */
static bool history_post_coda(size_t start, size_t len, int mod, wchar_t target) {
    if (!is_shape_modifier(mod)) return false;
    if (len == 0 || is_vowel(hist_ptr(start + len - 1)->ch)) return false;
    for (size_t i = 0; i < len; i++) {
        uint16_t m = c_get(hist_ptr(start + i)->ch);
        if ((m & CM_VOWEL_MASK) && post_coda_row_matches(CM_ROW(m), mod, target)) return true;
    }
    return false;
}

/* Keep literal and first-key handling free of the large transaction frame. */
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static intptr_t process_composition(wchar_t ch, wchar_t *out, size_t *out_len) {
    /* The ring already contains the actual visible pre-key text. */
    size_t old_len = g_cur.len;
    /* Fail open if a future change violates the bounded active-prefix
       invariant. Never reconstruct an oversized or untrusted prefix. */
    if (old_len > MAX_VN_PREFIX + 1) { ime_reset(); return -1; }
    size_t history_start = g_hist_len - old_len;
    g_dirty_from = MAX_WORD;
    bool restore = false;
    if (g_maybe_full_raw) {
        for (size_t i = 0; i < old_len; i++) {
            if (g_cur.ent[i].rlen == MAX_RAW_KEYS) { restore = true; break; }
        }
        g_maybe_full_raw = restore;
    }
    if (restore) {
        size_t len = collect_raw(out);
        out[len++] = ch;
        return restore_literal(history_start, old_len, len, ch, out, out_len);
    }

    if (g_pending_post_coda_key) {
        bool recovered = false;
        g_pending_post_coda_key = false;
        if (pending_key_can_be_tone(ch)) {
            wchar_t pending_ch = g_cur.buf[--g_cur.len];
            g_cur.vowels &= ~(1u << g_cur.len);
            uint32_t order = g_key_order;
            g_key_order = hist_ptr(history_start + g_cur.len)->order[0];
            int pending_mod = key_command(pending_ch) >> 4;
            wchar_t pending_target = shape_target(pending_mod, pending_ch);
            recovered = is_shape_modifier(pending_mod) && apply_mod(pending_mod, pending_target, pending_ch, true, history_start) &&
                        g_cur.is_vn && can_set_tone(g_cur.buf, g_cur.len, tone_command(ch));
            g_key_order = order;
            if (!recovered) {
                g_cur.len = old_len;
                restore_cur_entries(history_start, old_len);
            }
        }
        if (recovered) {
            /* The pending character has already been removed from the mask. */
            g_cur.vc = vowel_count(g_cur.vowels);
        }
        if (!recovered) {
            g_cur.buf[g_cur.len] = ch;
            literal_set(&g_cur.ent[g_cur.len++], ch, g_key_order);
            restore = true;
            goto commit;
        }
    }

    size_t prev = g_cur.len;
    bool handled = false, vowels_changed = false, tone_only = false;
    ModResult mod_result = MOD_FAILED;
    uint8_t command = key_command(ch);
    int tone_cmd = (command & 15) - 1, mod = command >> 4;
    wchar_t target = shape_target(mod, ch);

    size_t vc = g_cur.vc;

    if (mod == SHAPE_D) {
        if (g_cur.len > 0 && strip_all(g_cur.buf[0]) == L'd') {
            wchar_t c0 = g_cur.buf[0];
            bool up = is_upper(c0);
            if (c0 == L'đ' || c0 == L'Đ') {
                g_cur.buf[0] = up ? L'D' : L'd';
                if (g_cur.ent[0].rlen > 1) {
                    mark_dirty(0);
                    g_cur.ent[0].rlen--;
                }
                g_cur.is_vn = false;
            } else {
                g_cur.buf[0] = up ? L'Đ' : L'đ';
                raw_add(0, ch);
                handled = true;
            }
        }
    } else if (mod > 0) {
        bool has_vowel = vc > 0;
        if (mod == SHAPE_W && !has_vowel) {
            wchar_t u_ch = is_upper(ch) ? L'Ư' : L'ư';
            g_cur.buf[g_cur.len] = u_ch;
            mark_dirty(g_cur.len);
            literal_set(&g_cur.ent[g_cur.len++], ch, g_key_order);
            handled = true;
        } else if (has_vowel) {
            mod_result = apply_mod(mod, target, ch, false, history_start);
            handled = mod_result != MOD_FAILED;
        }
        vowels_changed = handled;
    } else if (tone_cmd >= 0) {
        /* The prefix is already valid: ordinary keys leave a validated
           word, and the pending-key path above either validates or exits. */
        int cur_tone = 0;
        for (uint32_t remaining = g_cur.vowels; remaining; remaining &= remaining - 1) {
            size_t i = (size_t)__builtin_ctz(remaining);
            int t = CM_TONE(c_get(g_cur.buf[i]));
            if (t) cur_tone = t;
        }
        if ((tone_cmd == 0 && cur_tone > 0) || (tone_cmd > 0 && vc > 0 && (cur_tone == tone_cmd || tone_allowed_coda(g_cur.buf, g_cur.len, tone_cmd)))) {
            if (tone_cmd == 0 || cur_tone == tone_cmd) {
                tone_only = !sync_vowels(0, 0);
                for (uint32_t remaining = g_cur.vowels; remaining; remaining &= remaining - 1) {
                    size_t i = (size_t)__builtin_ctz(remaining);
                    HistEntry *e = &g_cur.ent[i];
                    for (size_t j = e->rlen; j-- > 1; )
                        if (tone_command(e->raw[j]) >= 0) raw_remove_at(i, j);
                }
                if (tone_cmd == 0) handled = true; else g_cur.is_vn = false;
            } else {
                tone_only = !sync_vowels(tone_cmd, ch);
                handled = true;
            }
            vowels_changed = handled;
        }
    }

    if (!handled) {
        g_cur.buf[g_cur.len] = ch;
        mark_dirty(g_cur.len);
        literal_set(&g_cur.ent[g_cur.len++], ch, g_key_order);
        if (is_vowel(ch)) {
            vowels_changed = true;
            g_cur.vowels |= 1u << (g_cur.len - 1);
            g_cur.vc++;
        }
    } else if (mod == SHAPE_W && vc == 0) {
        /* The standalone Telex w command appended a vowel. */
        g_cur.vc = 1;
        g_cur.vowels = 1u << (g_cur.len - 1);
    }
    if (g_cur.is_vn) {
        /* Successful ordinary modifiers and handled tone commands already
           normalized the same vowels. Shape normalization is idempotent. */
        bool normalize = mod_result < MOD_PREFIX && !(handled && tone_cmd >= 0 && mod == 0) &&
                         (vc >= 2 || (vowels_changed && vc > 0));
        /* Adding a consonant after an existing coda cannot move a tone or
           trigger the open-to-closed vowel shape transition a second time. */
        if (normalize && !handled && !vowels_changed && prev == old_len &&
            g_dirty_from == old_len && vc >= 2 &&
            !(g_cur.vowels & (1u << (old_len - 1)))) normalize = false;
        if (normalize) sync_vowels(-1, 0);
        /* Prefix acceptance ignores tone; when normalization did not alter
           vowel shape, a handled tone command retains the prior validity. */
        bool simple_append = !handled && !normalize && prev == old_len && g_dirty_from == old_len;
        if (mod_result == MOD_PREFIX || (handled && tone_only) || (simple_append ? validate_simple_append(ch) :
                                      is_valid_vn(g_cur.buf, g_cur.len, false))) {
            /* An ordinary append without normalization cannot change the
               old prefix, except if the pending-key path modified it. */
            if (simple_append) {
                hist_push_literal(ch, g_key_order);
                return -1;
            }
        } else {
            if (prev == old_len && history_post_coda(history_start, old_len, mod, target))
                g_pending_post_coda_key = true;
            else {
                if (simple_append) goto invalid_simple_append;
                restore = true;
            }
        }
    }

    goto commit;

invalid_simple_append:
    /* A literal prefix needs only the new history entry, not rollback. */
    if (g_key_order == g_cur.len) {
        size_t i = 0;
        for (; i < old_len; i++) {
            const HistEntry *e = &g_cur.ent[i];
            if (e->rlen != 1 || e->ch != e->raw[0] || e->order[0] != i + 1) break;
        }
        if (i == old_len) {
            g_cur.is_vn = false;
            g_maybe_full_raw = false;
            hist_push_literal(ch, g_key_order);
            return -1;
        }
    }
    restore = true;

commit:
    if (restore) {
        size_t len = collect_raw(out);
        return restore_literal(history_start, old_len, len, ch, out, out_len);
    }
    /* Keep unchanged history entries in place. Raw-only changes still
       participate in the commit, even when no visible character changed. */
    size_t cp = history_prefix(history_start, old_len, g_cur.buf, g_cur.len);
    size_t start = cp < g_dirty_from ? cp : g_dirty_from;
    hist_drop(old_len - start);
    for (size_t i = start; i < g_cur.len; i++) {
        g_cur.ent[i].ch = g_cur.buf[i];
        hist_push(&g_cur.ent[i]);
    }
    return replacement_at(cp, old_len, g_cur.buf, g_cur.len, ch, out, out_len);
}

intptr_t ime_process(wchar_t ch, wchar_t *out, size_t *out_len) {
    *out_len = 0;
    g_key_order = ++g_raw_order;
    if (!g_cur.is_vn) {
        if (g_cur.len > 0 && g_cur.len < MAX_WORD - 1) {
            g_cur.buf[g_cur.len] = ch;
            literal_set(&g_cur.ent[g_cur.len++], ch, g_key_order);
        } else {
            g_cur.len = 0; /* Oversized literal word: never rewrite a truncated prefix. */
        }
        hist_push_literal(ch, g_key_order);
        return -1;
    }

    /* Empty composition: a single key cannot need tone relocation,
       modifier rollback or a history suffix rewrite. */
    if (g_cur.len == 0 && !g_pending_post_coda_key) {
        wchar_t visible = ch;
        if (((uint32_t)ch | 32u) == L'w')
            visible = ch == L'W' ? L'Ư' : L'ư';
        uint16_t m = c_get(visible);
        wchar_t plain = CM_PLAIN(m);
        bool valid = (m & CM_VOWEL_MASK) ||
                     (plain >= L'a' && plain <= L'z' &&
                      (0x00AFBCCE & (1u << (plain - L'a'))));
        if (!valid) {
            g_cur.is_vn = false;
            g_pending_post_coda_key = false;
            g_maybe_full_raw = false;
            g_raw_order = 1;
            g_cur.len = 1;
            g_cur.buf[0] = ch;
            literal_set(&g_cur.ent[0], ch, 1);
            hist_push_literal(ch, 1);
            return -1;
        }
        g_cur.len = 1;
        g_cur.vc = (m & CM_VOWEL_MASK) != 0;
        g_cur.vowels = g_cur.vc;
        g_cur.buf[0] = visible;
        literal_set(&g_cur.ent[0], ch, g_key_order);
        g_cur.ent[0].ch = visible;
        HistEntry *h = hist_next();
        literal_set(h, ch, g_key_order);
        h->ch = visible;
        if (visible == ch) return -1;
        out[0] = visible;
        *out_len = 1;
        return 0;
    }

    return process_composition(ch, out, out_len);
}

/* Rare invalid completion: reserve scratch on the stack only when needed,
   not for the lifetime of the process or on every delimiter. */
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void finish_restore_literal(void) {
    if (g_cur.len > MAX_VN_PREFIX + 1) { ime_reset(); return; }
    wchar_t raw[MAX_REPLACE_CHARS];
    size_t raw_len = collect_raw(raw);
    size_t cp = 0;
    while (cp < g_cur.len && cp < raw_len && g_cur.buf[cp] == raw[cp]) cp++;
    if (cp < g_cur.len || g_cur.len != raw_len) {
        if (ime_send_replace(g_cur.len - cp, raw + cp, raw_len - cp))
            commit_literal(g_cur.len, raw, raw_len);
        else
            ime_reset(); /* A partial/failed injection makes history untrustworthy. */
    }
}

void ime_finish_word(wchar_t delim) {
    bool pending = g_pending_post_coda_key;
    g_pending_post_coda_key = false;
    bool uppercase_acronym = false;
    if (g_cur.is_vn && g_cur.len == 1 && g_cur.ent[0].rlen == 2 &&
        is_upper(g_cur.buf[0]) && CM_TONE(c_get(g_cur.buf[0])) > 0 && is_upper(g_cur.ent[0].raw[0]) &&
        is_upper(g_cur.ent[0].raw[1]) && g_hist_len > 1) {
        size_t start = g_hist_len;
        while (start > 0 && ime_is_word_char(hist_ptr(start - 1)->ch)) start--;
        uppercase_acronym = start > 0 && hist_ptr(start - 1)->ch == L'/';
    }
    if (g_cur.len > 0 && g_cur.is_vn && (uppercase_acronym || !(pending ? is_valid_vn(g_cur.buf, g_cur.len, true) :
                                validate_complete_cached(g_cur.buf, g_cur.len, g_cur.vowels)))) {
        finish_restore_literal();
    }
    hist_push_literal(delim, 0);
    g_cur.len = 0;
    g_cur.is_vn = true;
    g_cur.vc = 0;
    g_cur.vowels = 0;
    g_raw_order = g_key_order = 0;
    g_maybe_full_raw = false;
}
