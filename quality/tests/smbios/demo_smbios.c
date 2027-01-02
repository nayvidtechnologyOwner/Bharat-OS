/* SPDX-License-Identifier: MIT
 * Host diagnostic demonstration for the SMBIOS parser.
 * Reads a deterministic SMBIOS fixture file and prints inventory.
 * Values come from the fixture; nothing is hardcoded.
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

int main(int argc, char **argv) {
    static char default_path[1024];
    snprintf(default_path, sizeof(default_path), "%s/smbios_2x.bin", SMBIOS_FIXTURE_DIR);
    const char *path = (argc > 1) ? argv[1] : default_path;
    size_t len = 0;
    unsigned char *buf = read_file(path, &len);
    if (!buf) {
        fprintf(stderr, "cannot read %s\n", path);
        return 1;
    }

    /* The file is entry point followed by table. Determine entry size. */
    smbios_entry_point_t ep;
    smbios_result_t r = smbios_parse_entry_point(buf, len, &ep);
    if (r != SMBIOS_OK) {
        fprintf(stderr, "entry point parse failed: %d\n", (int)r);
        free(buf);
        return 1;
    }
    size_t ep_size = (ep.kind == SMBIOS_ENTRY_3X) ? 24u : 31u;
    const unsigned char *table = buf + ep_size;
    size_t table_len = len - ep_size;

    smbios_inventory_t inv;
    r = smbios_parse_table(table, table_len, &ep, &inv);
    if (r != SMBIOS_OK) {
        fprintf(stderr, "table parse failed: %d\n", (int)r);
        free(buf);
        return 1;
    }

    /* Redact identifiers by default for diagnostic output. */
    smbios_inventory_redact(&inv);

    printf("SMBIOS version: %u.%u\n", inv.smbios_major, inv.smbios_minor);
    if (inv.has_system) {
        printf("System manufacturer: %s\n", inv.system.manufacturer);
        printf("System model: %s\n", inv.system.product_name);
    }
    if (inv.has_bios) {
        printf("Firmware version: %s\n", inv.bios.version);
    }
    printf("CPU sockets: %u\n", inv.cpu_socket_count);
    uint32_t cores = 0, threads = 0;
    for (size_t i = 0; i < inv.processor_count; i++) {
        cores += inv.processors[i].reported_cores;
        threads += inv.processors[i].reported_threads;
    }
    printf("Reported CPU cores: %u\n", cores);
    printf("Reported CPU threads: %u\n", threads);
    uint64_t mib = inv.installed_memory_bytes / (1024ULL * 1024ULL);
    uint64_t gib = inv.installed_memory_bytes / (1024ULL * 1024ULL * 1024ULL);
    if (inv.installed_memory_bytes != 0 && (inv.installed_memory_bytes % (1024ULL*1024ULL*1024ULL)) == 0) {
        printf("Installed memory: %llu GiB\n", (unsigned long long)gib);
    } else {
        printf("Installed memory: %llu MiB\n", (unsigned long long)mib);
    }
    printf("Memory devices: %zu\n", inv.memory_device_count);
    printf("Identifiers redacted: %s\n", inv.identifiers_redacted ? "yes" : "no");

    free(buf);
    return 0;
}
