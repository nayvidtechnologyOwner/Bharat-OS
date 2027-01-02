/* Unauthorized kernel-private include fixture. */
#include <lib/base/string.h>

void bh_fixture_zero(void *memory, unsigned long size) {
    memset(memory, 0, size);
}
