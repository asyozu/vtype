/* Compare every emitted INPUT field with the pre-optimization batch builder.
   On Windows use the actual SDK layout; on Linux use a Win64-compatible mock.
   This verifies event construction, not live SendInput or hook scheduling. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/engine.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
typedef uintptr_t ULONG_PTR;
typedef uint16_t WORD;
typedef struct { WORD wVk, wScan; uint32_t dwFlags, time; ULONG_PTR dwExtraInfo; } KEYBDINPUT;
typedef struct { uint32_t type; union { KEYBDINPUT ki; uint64_t pad[4]; }; } INPUT;
#define INPUT_KEYBOARD 1
#define VK_BACK 8
#define KEYEVENTF_KEYUP 2
#define KEYEVENTF_UNICODE 4
#endif
#include "../src/input_batch.h"
static INPUT actual[MAX_INPUTS], expected[MAX_INPUTS];
static InputBatchState state;
static uint32_t rng = 0x93ac174bu;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static void check(size_t back, const wchar_t *text, size_t len) {
    size_t total = (back + len) * 2, idx = 0;
    for (size_t i = 0; i < back * 2; i++, idx++) {
        expected[idx].ki.wVk = VK_BACK;
        expected[idx].ki.wScan = 0;
        expected[idx].ki.dwFlags = (i & 1) ? KEYEVENTF_KEYUP : 0;
    }
    for (size_t i = 0; i < len * 2; i++, idx++) {
        expected[idx].ki.wVk = 0;
        expected[idx].ki.wScan = (WORD)text[i >> 1];
        expected[idx].ki.dwFlags = KEYEVENTF_UNICODE | ((i & 1) ? KEYEVENTF_KEYUP : 0);
    }
    size_t before_back = state.backspaces, before_text = state.unicode;
    assert(input_batch_prepare(actual, &state, back, text, len) == total);
    assert(state.backspaces == (before_back > back ? before_back : back));
    assert(state.unicode == (before_text > len ? before_text : len));
    assert(memcmp(input_batch_begin(actual, back), expected, total * sizeof(INPUT)) == 0);
    /* Untouched slots remain zero, including those before the deletion prefix. */
    static const INPUT zero = {0};
    if (state.backspaces < MAX_BACKSPACES)
        assert(memcmp(input_batch_begin(actual, state.backspaces) - 1, &zero, sizeof zero) == 0);
    if (state.unicode < MAX_REPLACE_CHARS)
        assert(memcmp(actual + INPUT_BATCH_PIVOT + state.unicode * 2, &zero, sizeof zero) == 0);
}
int main(void) {
    for (size_t i = 0; i < MAX_INPUTS; i++) { expected[i].type = INPUT_KEYBOARD; expected[i].ki.dwExtraInfo = INJECTED_TAG; }
    wchar_t text[MAX_REPLACE_CHARS];
    for (size_t i = 0; i < MAX_REPLACE_CHARS; i++) text[i] = (wchar_t)(rnd() & 0xffffu);
    check(0, text, 0); check(1, text, 1);
    for (size_t i = 0; i < 100000; i++) {
        size_t b = rnd() % (MAX_BACKSPACES + 1), n = rnd() % (MAX_REPLACE_CHARS + 1);
        check(b, text, n);
    }
    check(MAX_BACKSPACES, text, MAX_REPLACE_CHARS);
    assert(input_batch_prepare(actual, &state, MAX_INPUTS, text, 0) > MAX_INPUTS);
    assert(input_batch_prepare(actual, &state, 0, text, SIZE_MAX) > MAX_INPUTS);
    assert(input_batch_prepare(actual, &state, MAX_BACKSPACES + 1, text, 0) > MAX_INPUTS);
    assert(input_batch_prepare(actual, &state, 0, text, MAX_REPLACE_CHARS + 1) > MAX_INPUTS);
    puts("100003 input batches and overflow checks passed");
    return 0;
}
