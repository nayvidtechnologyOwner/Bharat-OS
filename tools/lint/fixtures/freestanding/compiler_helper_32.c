/* 64-bit division on a 32-bit target needs a compiler runtime helper. */
typedef unsigned long long bh_fixture_u64;

bh_fixture_u64 bh_fixture_div64(bh_fixture_u64 a, bh_fixture_u64 b) {
    return a / b;
}
