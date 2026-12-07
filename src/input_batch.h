#ifndef VTYPE_INPUT_BATCH_H
#define VTYPE_INPUT_BATCH_H

/* Include after Windows declarations and ime.h. Zero-initialize the backing
   array and state once. A fixed pivot separates the maximum deletion prefix
   from the Unicode suffix. SendInput receives the occupied contiguous span,
   rather than always starting at array index zero. */
#define INJECTED_TAG ((ULONG_PTR)0x1337BEEF)
#define INPUT_BATCH_FIXED_PIVOT 1
#define INPUT_BATCH_PIVOT (MAX_BACKSPACES * 2)

typedef struct {
    uint16_t backspaces; /* initialized pairs before the pivot */
    uint16_t unicode;    /* initialized pairs after the pivot */
} InputBatchState;

static inline INPUT *input_batch_begin(INPUT *in, size_t backspaces) {
    return in + INPUT_BATCH_PIVOT - backspaces * 2;
}

/* Growth is rare; keep initialization outside the steady-state hot path. */
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void input_batch_grow(INPUT *in, InputBatchState *state,
                             size_t backspaces, size_t len) {
    if (backspaces > state->backspaces) {
        INPUT *p = input_batch_begin(in, backspaces);
        INPUT *end = input_batch_begin(in, state->backspaces);
        for (; p < end; p += 2) {
            p[0].type = p[1].type = INPUT_KEYBOARD;
            p[0].ki.wVk = p[1].ki.wVk = VK_BACK;
            p[0].ki.dwExtraInfo = p[1].ki.dwExtraInfo = INJECTED_TAG;
            p[1].ki.dwFlags = KEYEVENTF_KEYUP;
        }
        state->backspaces = (uint16_t)backspaces;
    }
    INPUT *text = in + INPUT_BATCH_PIVOT;
    if (len > state->unicode) {
        for (size_t i = state->unicode; i < len; i++) {
            INPUT *p = text + i * 2;
            p[0].type = p[1].type = INPUT_KEYBOARD;
            p[0].ki.dwExtraInfo = p[1].ki.dwExtraInfo = INJECTED_TAG;
            p[0].ki.dwFlags = KEYEVENTF_UNICODE;
            p[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        }
        state->unicode = (uint16_t)len;
    }
}

static inline size_t input_batch_prepare(INPUT *in, InputBatchState *state,
                                         size_t backspaces, const wchar_t *str, size_t len) {
    if (backspaces > MAX_BACKSPACES || len > MAX_REPLACE_CHARS) return MAX_INPUTS + 1;
    if (backspaces > state->backspaces || len > state->unicode)
        input_batch_grow(in, state, backspaces, len);
    INPUT *text = in + INPUT_BATCH_PIVOT;
    for (size_t i = 0; i < len; i++, text += 2)
        text[0].ki.wScan = text[1].ki.wScan = (WORD)str[i];
    return (backspaces + len) * 2;
}
#endif
