/* Unauthorized weak fallback fixture. */
#include <stddef.h>

__attribute__((weak)) void *memset(void *s, int c, size_t n) {
    unsigned char *p = s;
    while (n--) {
        *p++ = (unsigned char)c;
    }
    return s;
}

void _start(void) {
    char buffer[4];
    memset(buffer, 0, sizeof(buffer));
    for (;;) {
        __asm__ volatile("");
    }
}
