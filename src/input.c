#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "engine.h"
#include "ui.h"

#include "input_batch.h"

static INPUT s_in[MAX_INPUTS];
static InputBatchState s_in_state;

bool ime_send_replace(size_t backspaces, const wchar_t *str, size_t len) {
    size_t total = input_batch_prepare(s_in, &s_in_state, backspaces, str, len);
    if (total == 0 || total > MAX_INPUTS) return total == 0;
    return SendInput((UINT)total, input_batch_begin(s_in, backspaces), sizeof(INPUT)) == (UINT)total;
}

