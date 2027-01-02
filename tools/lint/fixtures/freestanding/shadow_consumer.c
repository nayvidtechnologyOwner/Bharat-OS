/* Consumes a shadowed string.h when the shadow directory is first on -I. */
#include <string.h>

size_t bh_fixture_shadow_use(const char *text) {
    return strlen(text);
}
