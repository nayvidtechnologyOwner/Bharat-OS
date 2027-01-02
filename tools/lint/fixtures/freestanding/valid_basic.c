/* Valid freestanding compilation: only compiler freestanding headers. */
#include <stddef.h>
#include <stdint.h>

static volatile uint32_t bh_fixture_word;

void bh_fixture_entry(void) {
    bh_fixture_word = (uint32_t)sizeof(uintptr_t);
}
