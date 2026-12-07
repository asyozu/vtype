#ifndef VTYPE_IME_H
#define VTYPE_IME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MAX_WORD   32
#define MAX_HIST   64
#define MAX_RAW_KEYS 8
/* A validated Vietnamese prefix is at most 3 onset + 3 vowel + 2 coda
   characters. At most one rejected post-coda key can remain pending;
   the next key either recovers the prefix or rolls it back immediately.
   Long literal words are retained in history but never reconstructed.
   Reserve 10 complete raw entries plus one extra incoming key. */
#define MAX_VN_PREFIX 8
#define MAX_ACTIVE_CHARS (MAX_VN_PREFIX + 2)
#define MAX_REPLACE_CHARS (MAX_ACTIVE_CHARS * MAX_RAW_KEYS + 1)
#define MAX_BACKSPACES MAX_ACTIVE_CHARS
#define MAX_INPUTS ((MAX_BACKSPACES + MAX_REPLACE_CHARS) * 2)

bool ime_send_replace(size_t backspaces, const wchar_t *str, size_t len);

void     ime_init(void);
void     ime_reset(void);
/* After initialization, empty history means the composition is reset. */
bool     ime_has_context(void);
bool     ime_is_word_char(wchar_t c);
/* reset_context: deletion range is unknown (Ctrl/Shift+Backspace). */
void     ime_backspace(bool reset_context);
void     ime_finish_word(wchar_t delim);
/* out must have room for MAX_REPLACE_CHARS wchar_t values. Only the
   first *out_len values are meaningful when the return value is >= 0. */
intptr_t ime_process(wchar_t ch, wchar_t *out, size_t *out_len);

#endif
