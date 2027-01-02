/* Duplicate strong memset definition fixture A. */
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
    memset(buffer, 0, sizeof(buffer));
    for (;;) {
        __asm__ volatile("");
    }
}
