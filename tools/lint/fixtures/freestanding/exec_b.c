/* Legitimate independent executable B with its own isolated memset. */
#include <stddef.h>

void *memset(void *s, int c, size_t n) {
    unsigned char *p = s;
    while (n--) {
        *p++ = (unsigned char)c;
    }
    return s;
}

void _start(void) {
    char buffer[4];
    memset(buffer, 2, sizeof(buffer));
    for (;;) {
        __asm__ volatile("");
    }
}
