#ifndef VTYPE_IME_H
#define VTYPE_IME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MAX_WORD   32
#define MAX_HIST   64
#define MAX_INPUTS ((MAX_WORD + 2) * 2)

bool ime_send_replace(size_t backspaces, const wchar_t *str, size_t len);

void     ime_init(void);
void     ime_reset(void);
void     ime_set_telex(bool is_telex);
bool     ime_get_telex(void);
bool     ime_is_word_char(wchar_t c);
void     ime_backspace(bool ctrl_held);
void     ime_finish_word(wchar_t delim);
intptr_t ime_process(wchar_t ch, wchar_t *out, size_t *out_len);

#endif