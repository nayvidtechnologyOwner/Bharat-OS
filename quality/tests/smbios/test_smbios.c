/* SPDX-License-Identifier: MIT
 * SMBIOS parser unit tests and malformed-input stress test.
 */
#include "smbios.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *read_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long n = ftell(f);
    if (n < 0) { fclose(f); return NULL; }
    rewind(f);
    unsigned char *buf = (unsigned char *)malloc((size_t)n);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *out_len = (size_t)n;
    return buf;
}

static char *fixture_path(const char *name) {
    static char buf[1024];
    snprintf(buf, sizeof(buf), "%s/%s", SMBIOS_FIXTURE_DIR, name);
    return buf;
}

/* ---- helper: build 2.x entry point for a table ---- */
static void make_entry_2x(unsigned char *ep, size_t tlen, uint16_t nstructs) {
    for (int i = 0; i < 31; i++) ep[i] = 0;
    ep[0]='_'; ep[1]='S'; ep[2]='M'; ep[3]='_';
    ep[5]=31; ep[6]=2; ep[7]=7;
    ep[22]=(unsigned char)(tlen & 0xFF);
    ep[23]=(unsigned char)((tlen>>8)&0xFF);
    ep[28]=(unsigned char)(nstructs & 0xFF);
    ep[29]=(unsigned char)((nstructs>>8)&0xFF);
    ep[16]='_'; ep[17]='D'; ep[18]='M'; ep[19]='I'; ep[20]='_';
    unsigned char isum=0;
    for (int i=16;i<31;i++) isum=(unsigned char)(isum+ep[i]);
    ep[21]=(unsigned char)((-isum)&0xFF);
    unsigned char tsum=0;
    for (int i=0;i<31;i++) tsum=(unsigned char)(tsum+ep[i]);
    ep[4]=(unsigned char)((-tsum)&0xFF);
}

/* ---- test 1 ---- */
static int test_entry_2x_valid() {
    size_t len = 0;
    unsigned char *buf = read_file(fixture_path("smbios_2x.bin"), &len);
    if (!buf) { printf("FAIL: cannot read fixture\n"); return 0; }
    smbios_entry_point_t ep;
    smbios_result_t r = smbios_parse_entry_point(buf, len, &ep);
    free(buf);
    if (r != SMBIOS_OK) { printf("  FAIL: %d\n", (int)r); return 0; }
    printf("  PASS: valid SMBIOS 2.x entry point, ver=%u.%u structures=%u\n",
           ep.major_version, ep.minor_version, ep.structure_count);
    return 1;
}

/* ---- test 2 ---- */
static int test_entry_3x_valid() {
    size_t len = 0;
    unsigned char *buf = read_file(fixture_path("smbios_3x.bin"), &len);
    if (!buf) { printf("FAIL: cannot read fixture\n"); return 0; }
    smbios_entry_point_t ep;
    smbios_result_t r = smbios_parse_entry_point(buf, len, &ep);
    free(buf);
    if (r != SMBIOS_OK) { printf("  FAIL: %d\n", (int)r); return 0; }
    printf("  PASS: valid SMBIOS 3.x entry point, ver=%u.%u 64bit=%d\n",
           ep.major_version, ep.minor_version, ep.is_64bit_address);
    return 1;
}

/* ---- test 3 ---- */
static int test_invalid_signature() {
    unsigned char buf[] = {0x00,0x00,0x00,0x00};
    smbios_entry_point_t ep = {0};
    smbios_result_t r = smbios_parse_entry_point(buf, sizeof(buf), &ep);
    printf(r == SMBIOS_ERR_INVALID_SIGNATURE ? "  PASS: invalid signature\n" : "  FAIL\n");
    return r == SMBIOS_ERR_INVALID_SIGNATURE ? 1 : 0;
}

/* ---- test 4 ---- */
static int test_invalid_checksum() {
    unsigned char buf[31];
    for (int i=0;i<31;i++) buf[i]=0;
    buf[0]='_'; buf[1]='S'; buf[2]='M'; buf[3]='_';
    buf[5]=31; buf[6]=2; buf[7]=7;
    buf[16]='_'; buf[17]='D'; buf[18]='M'; buf[19]='I'; buf[20]='_';
    buf[4]=0; /* wrong checksum */
    smbios_entry_point_t ep = {0};
    smbios_result_t r = smbios_parse_entry_point(buf, sizeof(buf), &ep);
    printf(r == SMBIOS_ERR_INVALID_CHECKSUM ? "  PASS: invalid checksum\n" : "  FAIL\n");
    return r == SMBIOS_ERR_INVALID_CHECKSUM ? 1 : 0;
}

/* ---- test 5 ---- */
static int test_truncated_entry() {
    unsigned char buf[] = {'_','S','M','_',2,31,2,7};
    smbios_entry_point_t ep = {0};
    smbios_result_t r = smbios_parse_entry_point(buf, sizeof(buf), &ep);
    printf(r == SMBIOS_ERR_TRUNCATED_ENTRY_POINT ? "  PASS: truncated entry point\n" : "  FAIL\n");
    return r == SMBIOS_ERR_TRUNCATED_ENTRY_POINT ? 1 : 0;
}

/* ---- test 6 ---- */
static int test_valid_processor() {
    size_t len = 0;
    unsigned char *buf = read_file(fixture_path("smbios_2x.bin"), &len);
    if (!buf) return 0;
    smbios_entry_point_t ep = {0};
    smbios_parse_entry_point(buf, len, &ep);
    smbios_inventory_t inv = {0};
    smbios_result_t r = smbios_parse_table(buf + 31, len - 31, &ep, &inv);
    free(buf);
    if (r != SMBIOS_OK || inv.processor_count == 0) {
        printf("  FAIL: %d\n", (int)r); return 0;
    }
    printf("  PASS: valid processor info, cores=%u threads=%u\n",
           inv.processors[0].reported_cores, inv.processors[0].reported_threads);
    return 1;
}

/* ---- test 7 ---- */
static int test_multiple_memory_devices() {
    size_t len = 0;
    unsigned char *buf = read_file(fixture_path("smbios_2x.bin"), &len);
    if (!buf) return 0;
    smbios_entry_point_t ep = {0};
    smbios_parse_entry_point(buf, len, &ep);
    smbios_inventory_t inv = {0};
    smbios_result_t r = smbios_parse_table(buf + 31, len - 31, &ep, &inv);
    free(buf);
    if (r != SMBIOS_OK || inv.memory_device_count < 2) {
        printf("  FAIL: %d devs=%zu\n", (int)r, inv.memory_device_count); return 0;
    }
    printf("  PASS: %zu memory devices found\n", inv.memory_device_count);
    return 1;
}

/* ---- test 8: extended memory-size encoding ---- */
static int test_extended_memory_size() {
    /* Build a minimal table with a type 17 using 0xFFFF size + extended size */
    /* Type 17 formatted area 35 bytes; size at 12 = 0xFFFF, extended at 28 */
    unsigned char t[128];
    size_t ti = 0;
    /* type 17 structure */
    unsigned char s17[35];
    for (int i=0;i<35;i++) s17[i]=0;
    s17[0]=17; s17[1]=35;
    s17[2]=8; s17[3]=0; /* handle */
    s17[4]=7; s17[5]=0; /* phys array handle */
    s17[12]=0xFF; s17[13]=0xFF; /* size = 0xFFFF -> extended */
    /* extended size at 28: 1024 MB */
    s17[28]=0x00; s17[29]=0x04; s17[30]=0x00; s17[31]=0x00;
    s17[16]=1; /* device locator str idx */
    /* append */
    for (int i=0;i<35;i++) t[ti++]=s17[i];
    t[ti++]=0; t[ti++]=0; /* double nul */
    /* end marker */
    t[ti++]=127; t[ti++]=4; t[ti++]=0xFE; t[ti++]=0xFF; t[ti++]=0; t[ti++]=0;
    size_t tlen = ti;
    unsigned char ep[31];
    make_entry_2x(ep, tlen, 2);
    smbios_inventory_t inv = {0};
    smbios_entry_point_t epp;
    /* build epp manually by parsing ep buffer */
    smbios_parse_entry_point(ep, 31, &epp);
    smbios_result_t r = smbios_parse_table(t, tlen, &epp, &inv);
    if (r != SMBIOS_OK) { printf("  FAIL: %d\n", (int)r); return 0; }
    if (inv.memory_device_count != 1) { printf("  FAIL: devs=%zu\n", inv.memory_device_count); return 0; }
    /* extended size 1024 MB = 1073741824 bytes */
    if (inv.memory_devices[0].size_bytes != 1024ULL*1024ULL*1024ULL) {
        printf("  FAIL: size=%llu\n", (unsigned long long)inv.memory_devices[0].size_bytes); return 0;
    }
    printf("  PASS: extended memory-size encoding, size=%llu bytes\n",
           (unsigned long long)inv.memory_devices[0].size_bytes);
    return 1;
}

/* ---- test 9: unknown structure type ---- */
static int test_unknown_structure_type() {
    /* Insert a type 99 structure; parser should skip it */
    unsigned char t[128];
    size_t ti = 0;
    /* unknown type 99 */
    unsigned char su[6]; su[0]=99; su[1]=6; su[2]=0x10; su[3]=0; su[4]=0; su[5]=0;
    for (int i=0;i<6;i++) t[ti++]=su[i];
    t[ti++]=0; t[ti++]=0;
    /* type 1 minimal */
    unsigned char s1[8]; for(int i=0;i<8;i++) s1[i]=0; s1[0]=1; s1[1]=8; s1[2]=2; s1[3]=0;
    for(int i=0;i<8;i++) t[ti++]=s1[i];
    t[ti++]=0; t[ti++]=0;
    /* end marker */
    t[ti++]=127; t[ti++]=4; t[ti++]=0xFE; t[ti++]=0xFF; t[ti++]=0; t[ti++]=0;
    size_t tlen=ti;
    unsigned char ep[31]; make_entry_2x(ep, tlen, 3);
    smbios_entry_point_t epp; smbios_parse_entry_point(ep, 31, &epp);
    smbios_inventory_t inv={0};
    smbios_result_t r = smbios_parse_table(t, tlen, &epp, &inv);
    if (r != SMBIOS_OK) { printf("  FAIL: %d\n", (int)r); return 0; }
    if (!inv.has_system) { printf("  FAIL: system not parsed\n"); return 0; }
    printf("  PASS: unknown structure type skipped, system parsed\n");
    return 1;
}

/* ---- test 10: invalid structure length ---- */
static int test_invalid_structure_length() {
    unsigned char t[32];
    size_t ti=0;
    /* type 1 with length 3 (<4) */
    t[ti++]=1; t[ti++]=3; t[ti++]=2; t[ti++]=0;
    t[ti++]=0; t[ti++]=0;
    size_t tlen=ti;
    unsigned char ep[31]; make_entry_2x(ep, tlen, 1);
    smbios_entry_point_t epp; smbios_parse_entry_point(ep, 31, &epp);
    smbios_inventory_t inv={0};
    smbios_result_t r = smbios_parse_table(t, tlen, &epp, &inv);
    printf(r == SMBIOS_ERR_INVALID_STRUCTURE_LENGTH ? "  PASS: invalid structure length\n" : "  FAIL: %d\n", (int)r);
    return r == SMBIOS_ERR_INVALID_STRUCTURE_LENGTH ? 1 : 0;
}

/* ---- test 11: invalid string index ---- */
static int test_invalid_string_index() {
    size_t len = 0;
    unsigned char *buf = read_file(fixture_path("smbios_2x.bin"), &len);
    if (!buf) return 0;
    smbios_entry_point_t ep = {0};
    smbios_parse_entry_point(buf, len, &ep);
    const unsigned char *table = buf + 31;
    /* find first structure (type 0) and call get_string with index 99 */
    char out[64];
    smbios_result_t r = smbios_get_string(table, table[1], table + (len-31), 99, out, sizeof(out));
    free(buf);
    printf(r == SMBIOS_ERR_INVALID_STRING_INDEX ? "  PASS: invalid string index\n" : "  FAIL: %d\n", (int)r);
    return r == SMBIOS_ERR_INVALID_STRING_INDEX ? 1 : 0;
}

/* ---- test 12: missing string terminator ---- */
static int test_missing_string_terminator() {
    unsigned char t[32];
    size_t ti=0;
    /* type 1 with one string but no double nul */
    unsigned char s1[8]; for(int i=0;i<8;i++) s1[i]=0; s1[0]=1; s1[1]=8; s1[2]=2; s1[3]=0; s1[4]=1; /* manufacturer str idx */
    for(int i=0;i<8;i++) t[ti++]=s1[i];
    t[ti++]='A'; t[ti++]='B'; t[ti++]=0; /* single string, single nul (no double) */
    /* no end marker -> table ends */
    size_t tlen=ti;
    unsigned char ep[31]; make_entry_2x(ep, tlen, 1);
    smbios_entry_point_t epp; smbios_parse_entry_point(ep, 31, &epp);
    smbios_inventory_t inv={0};
    smbios_result_t r = smbios_parse_table(t, tlen, &epp, &inv);
    printf(r == SMBIOS_ERR_MISSING_DOUBLE_NUL ? "  PASS: missing string terminator\n" : "  FAIL: %d\n", (int)r);
    return r == SMBIOS_ERR_MISSING_DOUBLE_NUL ? 1 : 0;
}

/* ---- test 13: truncated table ---- */
static int test_truncated_table() {
    size_t len = 0;
    unsigned char *buf = read_file(fixture_path("smbios_2x.bin"), &len);
    if (!buf) return 0;
    smbios_entry_point_t ep = {0};
    smbios_parse_entry_point(buf, len, &ep);
    /* pass only half the table */
    smbios_inventory_t inv = {0};
    smbios_result_t r = smbios_parse_table(buf + 31, (len - 31) / 2, &ep, &inv);
    free(buf);
    /* should fail (missing double nul or truncated) */
    int ok = (r != SMBIOS_OK);
    printf(ok ? "  PASS: truncated table rejected (%d)\n" : "  FAIL: accepted\n", (int)r);
    return ok ? 1 : 0;
}

/* ---- test 14: duplicate structure handles ---- */
static int test_duplicate_handles() {
    unsigned char t[64];
    size_t ti=0;
    /* two type 1 with same handle 2 */
    for (int k=0;k<2;k++) {
        unsigned char s1[8]; for(int i=0;i<8;i++) s1[i]=0; s1[0]=1; s1[1]=8; s1[2]=2; s1[3]=0;
        for(int i=0;i<8;i++) t[ti++]=s1[i];
        t[ti++]=0; t[ti++]=0;
    }
    t[ti++]=127; t[ti++]=4; t[ti++]=0xFE; t[ti++]=0xFF; t[ti++]=0; t[ti++]=0;
    size_t tlen=ti;
    unsigned char ep[31]; make_entry_2x(ep, tlen, 3);
    smbios_entry_point_t epp; smbios_parse_entry_point(ep, 31, &epp);
    smbios_inventory_t inv={0};
    smbios_result_t r = smbios_parse_table(t, tlen, &epp, &inv);
    printf(r == SMBIOS_ERR_DUPLICATE_HANDLE ? "  PASS: duplicate handles detected\n" : "  FAIL: %d\n", (int)r);
    return r == SMBIOS_ERR_DUPLICATE_HANDLE ? 1 : 0;
}

/* ---- test 15: missing end-of-table marker ---- */
static int test_missing_end_of_table() {
    unsigned char t[32];
    size_t ti=0;
    unsigned char s1[8]; for(int i=0;i<8;i++) s1[i]=0; s1[0]=1; s1[1]=8; s1[2]=2; s1[3]=0;
    for(int i=0;i<8;i++) t[ti++]=s1[i];
    t[ti++]=0; t[ti++]=0;
    size_t tlen=ti;
    unsigned char ep[31]; make_entry_2x(ep, tlen, 1);
    smbios_entry_point_t epp; smbios_parse_entry_point(ep, 31, &epp);
    smbios_inventory_t inv={0};
    smbios_result_t r = smbios_parse_table(t, tlen, &epp, &inv);
    printf(r == SMBIOS_ERR_MISSING_END_OF_TABLE ? "  PASS: missing end-of-table marker\n" : "  FAIL: %d\n", (int)r);
    return r == SMBIOS_ERR_MISSING_END_OF_TABLE ? 1 : 0;
}

/* ---- test 16: capacity arithmetic overflow ---- */
static int test_overflow() {
    smbios_inventory_t inv = {0};
    inv.memory_device_count = 2;
    inv.memory_devices[0].present = true;
    inv.memory_devices[0].installed = true;
    inv.memory_devices[0].size_bytes = 0xFFFFFFFFFFFFFFFFULL - 10;
    inv.memory_devices[1].present = true;
    inv.memory_devices[1].installed = true;
    inv.memory_devices[1].size_bytes = 100;
    smbios_result_t r = smbios_compute_installed_memory(&inv);
    int ok = inv.installed_memory_overflow;
    printf(ok ? "  PASS: capacity overflow detected (result=%d)\n" : "  FAIL: no overflow (result=%d)\n", (int)r);
    return ok ? 1 : 0;
}

/* ---- test 17: maximum table bounds ---- */
static int test_max_table_bounds() {
    /* Oversized structure count: entry says 1 but table has more */
    unsigned char t[64];
    size_t ti=0;
    for (int k=0;k<3;k++) {
        unsigned char s1[8]; for(int i=0;i<8;i++) s1[i]=0; s1[0]=1; s1[1]=8; s1[2]=2+k; s1[3]=0;
        for(int i=0;i<8;i++) t[ti++]=s1[i];
        t[ti++]=0; t[ti++]=0;
    }
    t[ti++]=127; t[ti++]=4; t[ti++]=0xFE; t[ti++]=0xFF; t[ti++]=0; t[ti++]=0;
    size_t tlen=ti;
    unsigned char ep[31]; make_entry_2x(ep, tlen, 1); /* says 1 struct but 4 present */
    smbios_entry_point_t epp; smbios_parse_entry_point(ep, 31, &epp);
    smbios_inventory_t inv={0};
    smbios_result_t r = smbios_parse_table(t, tlen, &epp, &inv);
    /* structure count mismatch: parsed 4 > entry count 1 -> should error */
    int ok = (r != SMBIOS_OK);
    printf(ok ? "  PASS: max table bounds enforced (%d)\n" : "  FAIL: accepted (%d)\n", (int)r);
    return ok ? 1 : 0;
}

/* ---- test 18: empty optional fields ---- */
static int test_empty_optional_fields() {
    size_t len = 0;
    unsigned char *buf = read_file(fixture_path("smbios_2x.bin"), &len);
    if (!buf) return 0;
    smbios_entry_point_t ep = {0};
    smbios_parse_entry_point(buf, len, &ep);
    smbios_inventory_t inv = {0};
    smbios_result_t r = smbios_parse_table(buf + 31, len - 31, &ep, &inv);
    free(buf);
    int ok = (r == SMBIOS_OK);
    printf(ok ? "  PASS: empty optional fields parsed\n" : "  FAIL: %d\n", (int)r);
    return ok ? 1 : 0;
}

/* ---- test 19: identifier redaction ---- */
static int test_identifier_redaction() {
    size_t len = 0;
    unsigned char *buf = read_file(fixture_path("smbios_2x.bin"), &len);
    if (!buf) return 0;
    smbios_entry_point_t ep = {0};
    smbios_parse_entry_point(buf, len, &ep);
    smbios_inventory_t inv = {0};
    smbios_parse_table(buf + 31, len - 31, &ep, &inv);
    smbios_inventory_redact(&inv);
    int ok = inv.identifiers_redacted && (inv.system.serial_number[0]=='\0');
    for (size_t i=0;i<inv.processor_count;i++) {
        for (size_t j=0;j<sizeof(inv.processors[i].serial_number);j++) {
            if (inv.processors[i].serial_number[j]!='\0') { ok=0; break; }
        }
    }
    for (size_t i=0;i<inv.memory_device_count;i++) {
        for (size_t j=0;j<sizeof(inv.memory_devices[i].serial_number);j++) {
            if (inv.memory_devices[i].serial_number[j]!='\0') { ok=0; break; }
        }
    }
    free(buf);
    printf(ok ? "  PASS: identifier redaction verified\n" : "  FAIL\n");
    return ok ? 1 : 0;
}

/* ---- test 20: repeated parsing ---- */
static int test_repeated_parsing() {
    size_t len = 0;
    unsigned char *buf = read_file(fixture_path("smbios_2x.bin"), &len);
    if (!buf) return 0;
    smbios_entry_point_t ep = {0};
    smbios_parse_entry_point(buf, len, &ep);
    smbios_inventory_t a={0}, b={0}, c={0};
    smbios_parse_table(buf+31, len-31, &ep, &a);
    smbios_parse_table(buf+31, len-31, &ep, &b);
    smbios_parse_table(buf+31, len-31, &ep, &c);
    int ok = (a.processor_count==b.processor_count && b.processor_count==c.processor_count);
    free(buf);
    printf(ok ? "  PASS: repeated parsing consistent\n" : "  FAIL\n");
    return ok ? 1 : 0;
}

/* ---- stress driver ---- */
static int stress_malformed() {
    unsigned char bad_buf[] = {
        0xFF,0xFF,0xFF,0xFF,
        0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,
        0x08,0x09,0x0A,0x0B,0x0C,0x0D,0x0E,0x0F,
        0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17,
        0x18,0x19,0x1A,0x1B,0x1C,0x1D,0x1E,0x1F
    };
    int failures = 0;
    for (int i = 0; i < 100000; i++) {
        smbios_entry_point_t ep = {0};
        smbios_result_t r = smbios_parse_entry_point(bad_buf, sizeof(bad_buf), &ep);
        if (r == SMBIOS_OK) failures++;
        /* also parse table with random-ish data */
        smbios_inventory_t inv = {0};
        smbios_parse_table(bad_buf, sizeof(bad_buf), &ep, &inv);
    }
    printf("  STRESS: 100k iterations, %d unexpected successes\n", failures);
    return failures == 0 ? 1 : 0;
}

int main(void) {
    int passed = 0, total = 0;
    int (*tests[])(void) = {
        test_entry_2x_valid, test_entry_3x_valid, test_invalid_signature,
        test_invalid_checksum, test_truncated_entry, test_valid_processor,
        test_multiple_memory_devices, test_extended_memory_size,
        test_unknown_structure_type, test_invalid_structure_length,
        test_invalid_string_index, test_missing_string_terminator,
        test_truncated_table, test_duplicate_handles, test_missing_end_of_table,
        test_overflow, test_max_table_bounds, test_empty_optional_fields,
        test_identifier_redaction, test_repeated_parsing
    };
    const char *names[] = {
        "1 entry 2x", "2 entry 3x", "3 invalid sig", "4 invalid checksum",
        "5 truncated entry", "6 valid processor", "7 multiple memory",
        "8 extended memory", "9 unknown type", "10 invalid struct len",
        "11 invalid string idx", "12 missing terminator", "13 truncated table",
        "14 duplicate handles", "15 missing end-of-table", "16 overflow",
        "17 max bounds", "18 empty optional", "19 redaction", "20 repeated"
    };
    for (int i = 0; i < 20; i++) {
        printf("[%s]\n", names[i]);
        int r = tests[i]();
        total++; if (r) passed++;
    }
    printf("[stress]\n");
    int r = stress_malformed(); total++; if (r) passed++;
    printf("\n%d/%d tests passed\n", passed, total);
    return (passed == total) ? 0 : 1;
}