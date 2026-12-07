#include <stddef.h>
#include <stdint.h>

#ifdef __GNUC__
__attribute__((used, optimize("no-tree-loop-distribute-patterns"))) void *memset(void *dst, int c, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    while (n--) *d++ = (uint8_t)c;
    return dst;
}
__attribute__((used, optimize("no-tree-loop-distribute-patterns"))) void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--) *d++ = *s++;
    return dst;
}
/* GCC may lower small overlapping history moves to memmove even with
   -nostdlib. Keep the runtime self-contained for different GCC versions. */
__attribute__((used, optimize("no-tree-loop-distribute-patterns"))) void *memmove(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if ((uintptr_t)d <= (uintptr_t)s || (uintptr_t)d - (uintptr_t)s >= n) {
        while (n--) *d++ = *s++;
    } else {
        while (n) { n--; d[n] = s[n]; }
    }
    return dst;
}
#endif

