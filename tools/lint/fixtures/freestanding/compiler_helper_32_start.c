/* 32-bit entry point that forces the 64-bit division helper dependency. */
typedef unsigned long long bh_fixture_u64;

bh_fixture_u64 bh_fixture_div64(bh_fixture_u64 a, bh_fixture_u64 b);

void _start(void) {
    volatile bh_fixture_u64 result = bh_fixture_div64(9, 3);
    (void)result;
    for (;;) {
        __asm__ volatile("");
    }
}
