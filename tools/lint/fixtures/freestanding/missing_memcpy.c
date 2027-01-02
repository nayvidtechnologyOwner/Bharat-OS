/* Missing memcpy implementation at the freestanding link boundary. */
#include <stddef.h>

void *memcpy(void *dest, const void *src, size_t n);

void _start(void) {
    char buffer[4];
    memcpy(buffer, "test", sizeof(buffer));
    for (;;) {
        __asm__ volatile("");
    }
}
