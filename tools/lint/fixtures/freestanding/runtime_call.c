/* Freestanding consumer that uses the approved runtime adapter header. */
#include <bharat/runtime/freestanding_string.h>

void _start(void) {
    char buffer[8];
    memset(buffer, 0, sizeof(buffer));
    memcpy(buffer, "fixture", 7);
    for (;;) {
        __asm__ volatile("");
    }
}
