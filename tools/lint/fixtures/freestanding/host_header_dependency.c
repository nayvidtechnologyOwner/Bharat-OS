/* Hosted include fixture: passes hosted test, fails freestanding link. */
#include <stddef.h>
#include <string.h>

size_t bh_fixture_strlen(const char *text) {
    return strlen(text);
}

int main(void) {
    return bh_fixture_strlen("hosted") == (size_t)6 ? 0 : 1;
}
