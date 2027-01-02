/* SPDX-License-Identifier: MIT */
#include "smbios.h"

/* ---- Little-endian readers ---- */
static uint16_t rd16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) {
        v = (v << 8) | p[i];
    }
    /* fix: little-endian */
    v = 0;
    for (int i = 0; i < 8; i++) {
        v |= ((uint64_t)p[i]) << (8 * i);
    }
    return v;
}

static void safe_str_copy(char *dst, size_t dst_size, const char *src) {
    if (dst_size == 0) return;
    size_t i = 0;
    while (i + 1 < dst_size && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

/* ---- Entry point parsing ---- */

smbios_result_t smbios_parse_entry_point(const uint8_t *buffer, size_t buffer_size,
                                          smbios_entry_point_t *out) {
    if (buffer == NULL || out == NULL) return SMBIOS_ERR_NULL;

    /* zero output */
    for (size_t i = 0; i < sizeof(*out); i++) ((unsigned char *)out)[i] = 0;

    /* Try SMBIOS 3.x first if signature matches */
    if (buffer[0] == '_' && buffer[1] == 'S' && buffer[2] == 'M' &&
        buffer[3] == '3' && buffer[4] == '_') {
        if (buffer_size < SMBIOS_3X_ENTRY_SIZE) return SMBIOS_ERR_TRUNCATED_ENTRY_POINT;
        /* 3.x */
        uint8_t length = buffer[6];
        if (length != SMBIOS_3X_ENTRY_SIZE) return SMBIOS_ERR_TRUNCATED_ENTRY_POINT;
        if (buffer_size < length) return SMBIOS_ERR_TRUNCATED_ENTRY_POINT;

        /* checksum over all length bytes */
        uint8_t sum = 0;
        for (size_t i = 0; i < length; i++) sum = (uint8_t)(sum + buffer[i]);
        if (sum != 0) return SMBIOS_ERR_INVALID_CHECKSUM;

        if (buffer[10] != 1) return SMBIOS_ERR_UNSUPPORTED_VERSION; /* entry point revision */

        out->kind = SMBIOS_ENTRY_3X;
        out->major_version = buffer[7];
        out->minor_version = buffer[8];
        out->docrev = buffer[9];
        out->entry_revision = buffer[10];
        out->table_length = rd32(buffer + 12); /* max size */
        out->table_address = rd64(buffer + 16);
        out->is_64bit_address = true;
        out->structure_count = 0;
        out->bcd_revision = 0;
        return SMBIOS_OK;
    }

    /* Try SMBIOS 2.x */
    if (buffer[0] == '_' && buffer[1] == 'S' && buffer[2] == 'M' && buffer[3] == '_') {
        if (buffer_size < SMBIOS_2X_ENTRY_SIZE) return SMBIOS_ERR_TRUNCATED_ENTRY_POINT;
        uint8_t length = buffer[5];
        if (length < SMBIOS_2X_ENTRY_SIZE) return SMBIOS_ERR_TRUNCATED_ENTRY_POINT;
        if (length > buffer_size) return SMBIOS_ERR_TRUNCATED_ENTRY_POINT;
        if (buffer_size < SMBIOS_2X_ENTRY_SIZE) return SMBIOS_ERR_TRUNCATED_ENTRY_POINT;

        /* intermediate anchor check */
        if (!(buffer[16] == '_' && buffer[17] == 'D' && buffer[18] == 'M' &&
              buffer[19] == 'I' && buffer[20] == '_')) {
            return SMBIOS_ERR_INVALID_SIGNATURE;
        }

        /* total checksum */
        uint8_t sum = 0;
        for (size_t i = 0; i < length; i++) sum = (uint8_t)(sum + buffer[i]);
        if (sum != 0) return SMBIOS_ERR_INVALID_CHECKSUM;

        /* intermediate checksum over 15 bytes from offset 16 */
        uint8_t isum = 0;
        for (size_t i = 16; i < 16 + 15 && i < length; i++) isum = (uint8_t)(isum + buffer[i]);
        if (isum != 0) return SMBIOS_ERR_INVALID_CHECKSUM;

        out->kind = SMBIOS_ENTRY_2X;
        out->major_version = buffer[6];
        out->minor_version = buffer[7];
        out->entry_revision = buffer[10];
        out->bcd_revision = buffer[30];
        out->table_length = rd16(buffer + 22);
        out->table_address = rd32(buffer + 24);
        out->is_64bit_address = false;
        out->structure_count = rd16(buffer + 28);
        out->docrev = 0;
        return SMBIOS_OK;
    }

    return SMBIOS_ERR_INVALID_SIGNATURE;
}

/* ---- String extraction ---- */

smbios_result_t smbios_get_string(const uint8_t *structure, uint8_t structure_length,
                                   const uint8_t *table_end,
                                   uint8_t string_index,
                                   char *out, size_t out_size) {
    if (structure == NULL || out == NULL || table_end == NULL) return SMBIOS_ERR_NULL;
    if (out_size == 0) return SMBIOS_ERR_NULL;

    out[0] = '\0';
    if (string_index == 0) return SMBIOS_OK;

    /* validate structure_length >= 4 */
    if (structure_length < 4) return SMBIOS_ERR_MALFORMED_STRUCTURE;

    const uint8_t *cursor = structure + structure_length;
    const uint8_t *str_area_end = table_end;

    /* advance to the (string_index)-th string */
    /* first string starts at cursor */
    const uint8_t *str_start = cursor;
    /* We need to skip (string_index-1) strings */
    const uint8_t *p = cursor;
    /* find start of desired string */
    for (uint8_t s = 1; s < string_index; s++) {
        /* advance past current string */
        while (p < str_area_end && *p != 0) p++;
        if (p >= str_area_end) return SMBIOS_ERR_INVALID_STRING_INDEX;
        p++; /* skip NUL */
        if (p >= str_area_end) return SMBIOS_ERR_INVALID_STRING_INDEX;
        if (*p == 0) {
            /* double nul -> no more strings */
            return SMBIOS_ERR_INVALID_STRING_INDEX;
        }
    }
    /* p now at desired string */
    if (p >= str_area_end) return SMBIOS_ERR_INVALID_STRING_INDEX;

    /* check it's not already double-nul (empty desired) */
    if (*p == 0) return SMBIOS_ERR_INVALID_STRING_INDEX;

    /* copy */
    size_t i = 0;
    while (p < str_area_end && *p != 0 && i + 1 < out_size) {
        out[i++] = (char)*p++;
    }
    out[i] = '\0';
    /* must have terminated with NUL within bounds */
    if (p >= str_area_end || *p != 0) {
        /* truncated string */
        return SMBIOS_ERR_INVALID_STRING_INDEX;
    }
    (void)str_start;
    (void)str_area_end;
    return SMBIOS_OK;
}

/* ---- Cache size computation ---- */
static uint64_t cache_size_from_field(uint16_t field) {
    if (field == 0) return 0;
    if (field == 0xFFFF) return 0;
    uint16_t val = field & 0x7FFF;
    if (field & 0x8000) {
        return (uint64_t)val * 64ULL * 1024ULL;
    } else {
        return (uint64_t)val * 1024ULL;
    }
}

/* ---- Main table parser ---- */

smbios_result_t smbios_parse_table(const uint8_t *table, size_t table_size,
                                    const smbios_entry_point_t *entry,
                                    smbios_inventory_t *inventory) {
    if (table == NULL || entry == NULL || inventory == NULL) return SMBIOS_ERR_NULL;

    /* zero inventory */
    for (size_t i = 0; i < sizeof(*inventory); i++) ((unsigned char *)inventory)[i] = 0;

    /* validate table size against entry */
    if (table_size == 0) return SMBIOS_ERR_INVALID_TABLE_LENGTH;
    if (entry->table_length > 0 && table_size > entry->table_length) {
        return SMBIOS_ERR_INVALID_TABLE_LENGTH;
    }

    inventory->entry_kind = entry->kind;
    inventory->smbios_major = entry->major_version;
    inventory->smbios_minor = entry->minor_version;

    /* seen handles */
    uint16_t seen_handles[SMBIOS_MAX_STRUCTURES];
    size_t seen_count = 0;

    size_t offset = 0;
    uint32_t struct_count = 0;
    bool end_found = false;

    /* max structures bound */
    uint32_t max_structs = SMBIOS_MAX_STRUCTURES;
    if (entry->kind == SMBIOS_ENTRY_2X && entry->structure_count > 0) {
        if (entry->structure_count < max_structs) max_structs = entry->structure_count;
        /* allow a bit of slack? require <= entry count + 1? We'll bound by entry count */
    }

    while (offset < table_size) {
        if (offset + 4 > table_size) {
            return SMBIOS_ERR_MALFORMED_STRUCTURE; /* truncated header */
        }
        uint8_t type = table[offset];
        uint8_t length = table[offset + 1];
        uint16_t handle = rd16(table + offset + 2);

        if (length < 4) return SMBIOS_ERR_INVALID_STRUCTURE_LENGTH;
        if ((size_t)offset + length > table_size) return SMBIOS_ERR_MALFORMED_STRUCTURE;

        /* duplicate handle check */
        for (size_t h = 0; h < seen_count; h++) {
            if (seen_handles[h] == handle) {
                inventory->duplicate_handle_found = true;
                inventory->duplicate_handle = handle;
                return SMBIOS_ERR_DUPLICATE_HANDLE;
            }
        }
        if (seen_count < SMBIOS_MAX_STRUCTURES) {
            seen_handles[seen_count++] = handle;
        }

        struct_count++;
        if (struct_count > max_structs) return SMBIOS_ERR_TOO_MANY_STRUCTURES;
        if (struct_count > SMBIOS_MAX_STRUCTURES) return SMBIOS_ERR_TOO_MANY_STRUCTURES;

        /* find double-NUL terminator for string table */
        size_t str_start = offset + length;
        size_t i = str_start;
        bool found_double = false;
        while (i + 1 < table_size) {
            if (table[i] == 0 && table[i + 1] == 0) {
                found_double = true;
                break;
            }
            i++;
        }
        if (!found_double) {
            return SMBIOS_ERR_MISSING_DOUBLE_NUL;
        }
        size_t struct_total = (i + 2) - offset;

        /* Decode based on type */
        const uint8_t *s = table + offset;

        /* helper to get string index safely */
        /* Type 0 */
        if (type == 0) {
            if (inventory->has_bios) { /* allow overwrite? keep first */ }
            else {
                smbios_bios_info_t *b = &inventory->bios;
                /* zero */
                for (size_t z = 0; z < sizeof(*b); z++) ((unsigned char *)b)[z] = 0;
                b->present = true;
                inventory->has_bios = true;
                /* strings */
                if (length >= 5) {
                    uint8_t vi = s[4];
                    (void)smbios_get_string(s, length, table + table_size, vi, b->vendor, sizeof(b->vendor));
                }
                if (length >= 6) {
                    uint8_t vi = s[5];
                    (void)smbios_get_string(s, length, table + table_size, vi, b->version, sizeof(b->version));
                }
                if (length >= 7) b->starting_segment = rd16(s + 6);
                if (length >= 9) {
                    uint8_t vi = s[8];
                    (void)smbios_get_string(s, length, table + table_size, vi, b->release_date, sizeof(b->release_date));
                }
                if (length >= 10) {
                    b->rom_size_code = s[9];
                    if (b->rom_size_code == 0xFF && length >= 0x1E + 1) {
                        b->rom_size_bytes = (uint64_t)rd32(s + 0x1A) * 0x1000000ULL;
                    } else {
                        b->rom_size_bytes = (uint64_t)(b->rom_size_code + 1) * 64ULL * 1024ULL;
                    }
                }
                if (length >= 18) {
                    b->characteristics = rd64(s + 10);
                }
                if (length >= 19) b->characteristics_ext1 = s[18];
                if (length >= 20) b->characteristics_ext2 = s[19];
                /* firmware revision from major/minor if available */
                if (length >= 22) {
                    /* store as "major.minor" in firmware_revision */
                    char buf[16];
                    uint8_t maj = s[20];
                    uint8_t min = s[21];
                    /* format manually */
                    /* simple: convert maj */
                    char tmp[8];
                    size_t ti = 0;
                    if (maj == 0) tmp[ti++] = '0';
                    else {
                        uint8_t x = maj;
                        char rev[8]; size_t ri = 0;
                        while (x > 0) { rev[ri++] = (char)('0' + (x % 10)); x /= 10; }
                        while (ri > 0) tmp[ti++] = rev[--ri];
                    }
                    tmp[ti] = '\0';
                    /* copy */
                    size_t k = 0;
                    while (tmp[k] != '\0' && k < sizeof(buf)-1) { buf[k] = tmp[k]; k++; }
                    buf[k++] = '.';
                    /* minor */
                    if (min == 0) { if (k < sizeof(buf)-1) buf[k++] = '0'; }
                    else {
                        uint8_t x = min;
                        char rev[8]; size_t ri = 0;
                        while (x > 0) { rev[ri++] = (char)('0' + (x % 10)); x /= 10; }
                        while (ri > 0 && k < sizeof(buf)-1) buf[k++] = rev[--ri];
                    }
                    buf[k] = '\0';
                    safe_str_copy(b->firmware_revision, sizeof(b->firmware_revision), buf);
                } else {
                    safe_str_copy(b->firmware_revision, sizeof(b->firmware_revision), b->version);
                }
                if (length >= 24) {
                    uint8_t maj = s[22];
                    uint8_t min = s[23];
                    char buf[16];
                    /* format maj.minor for system revision */
                    size_t k = 0;
                    /* reuse simple conversion */
                    char num[8];
                    /* major */
                    size_t ni = 0;
                    if (maj == 0) num[ni++] = '0';
                    else {
                        uint8_t x = maj; char r[8]; size_t ri=0;
                        while (x>0){r[ri++]='0'+(x%10);x/=10;}
                        while (ri>0) num[ni++]=r[--ri];
                    }
                    num[ni]='\0';
                    size_t j=0;
                    while (num[j] && j<sizeof(buf)-1) buf[k++]=num[j++];
                    if (k<sizeof(buf)-1) buf[k++]='.';
                    ni=0;
                    if (min==0) num[ni++]='0';
                    else {
                        uint8_t x=min; char r[8]; size_t ri=0;
                        while (x>0){r[ri++]='0'+(x%10);x/=10;}
                        while (ri>0) num[ni++]=r[--ri];
                    }
                    num[ni]='\0';
                    j=0;
                    while (num[j] && k<sizeof(buf)-1) buf[k++]=num[j++];
                    buf[k]='\0';
                    safe_str_copy(b->system_revision, sizeof(b->system_revision), buf);
                }
            }
        }
        /* Type 1 */
        else if (type == 1) {
            if (!inventory->has_system) {
                smbios_system_info_t *sys = &inventory->system;
                for (size_t z = 0; z < sizeof(*sys); z++) ((unsigned char *)sys)[z] = 0;
                sys->present = true;
                inventory->has_system = true;
                if (length >= 5) {
                    uint8_t vi = s[4];
                    (void)smbios_get_string(s, length, table + table_size, vi, sys->manufacturer, sizeof(sys->manufacturer));
                }
                if (length >= 6) {
                    uint8_t vi = s[5];
                    (void)smbios_get_string(s, length, table + table_size, vi, sys->product_name, sizeof(sys->product_name));
                }
                if (length >= 7) {
                    uint8_t vi = s[6];
                    (void)smbios_get_string(s, length, table + table_size, vi, sys->version, sizeof(sys->version));
                }
                if (length >= 8) {
                    uint8_t vi = s[7];
                    (void)smbios_get_string(s, length, table + table_size, vi, sys->serial_number, sizeof(sys->serial_number));
                }
                if (length >= 24) {
                    for (int u = 0; u < 16; u++) sys->uuid[u] = s[8 + u];
                    /* validity */
                    bool all0 = true, allF = true;
                    for (int u = 0; u < 16; u++) {
                        if (sys->uuid[u] != 0) all0 = false;
                        if (sys->uuid[u] != 0xFF) allF = false;
                    }
                    sys->uuid_valid = !(all0 || allF);
                }
                if (length >= 25) sys->wake_up_type = s[24];
                if (length >= 26) {
                    uint8_t vi = s[25];
                    (void)smbios_get_string(s, length, table + table_size, vi, sys->sku_number, sizeof(sys->sku_number));
                }
                if (length >= 27) {
                    uint8_t vi = s[26];
                    (void)smbios_get_string(s, length, table + table_size, vi, sys->family, sizeof(sys->family));
                }
            }
        }
        /* Type 2 */
        else if (type == 2) {
            if (inventory->baseboard_count < SMBIOS_MAX_BASEBOARDS) {
                smbios_baseboard_info_t *bb = &inventory->baseboards[inventory->baseboard_count];
                for (size_t z = 0; z < sizeof(*bb); z++) ((unsigned char *)bb)[z] = 0;
                bb->present = true;
                if (length >= 5) {
                    uint8_t vi = s[4];
                    (void)smbios_get_string(s, length, table + table_size, vi, bb->manufacturer, sizeof(bb->manufacturer));
                }
                if (length >= 6) {
                    uint8_t vi = s[5];
                    (void)smbios_get_string(s, length, table + table_size, vi, bb->product_name, sizeof(bb->product_name));
                }
                if (length >= 7) {
                    uint8_t vi = s[6];
                    (void)smbios_get_string(s, length, table + table_size, vi, bb->version, sizeof(bb->version));
                }
                if (length >= 8) {
                    uint8_t vi = s[7];
                    (void)smbios_get_string(s, length, table + table_size, vi, bb->serial_number, sizeof(bb->serial_number));
                }
                if (length >= 9) {
                    uint8_t vi = s[8];
                    (void)smbios_get_string(s, length, table + table_size, vi, bb->asset_tag, sizeof(bb->asset_tag));
                }
                if (length >= 10) bb->feature_flags = s[9];
                if (length >= 12) bb->chassis_handle = rd16(s + 10);
                if (length >= 13) bb->board_type = s[12];
                inventory->baseboard_count++;
            }
        }
        /* Type 3 */
        else if (type == 3) {
            if (inventory->enclosure_count < SMBIOS_MAX_ENCLOSURES) {
                smbios_enclosure_info_t *en = &inventory->enclosures[inventory->enclosure_count];
                for (size_t z = 0; z < sizeof(*en); z++) ((unsigned char *)en)[z] = 0;
                en->present = true;
                if (length >= 5) {
                    uint8_t vi = s[4];
                    (void)smbios_get_string(s, length, table + table_size, vi, en->manufacturer, sizeof(en->manufacturer));
                }
                if (length >= 6) en->type = s[5];
                if (length >= 7) {
                    uint8_t vi = s[6];
                    (void)smbios_get_string(s, length, table + table_size, vi, en->version, sizeof(en->version));
                }
                if (length >= 8) {
                    uint8_t vi = s[7];
                    (void)smbios_get_string(s, length, table + table_size, vi, en->serial_number, sizeof(en->serial_number));
                }
                if (length >= 9) {
                    uint8_t vi = s[8];
                    (void)smbios_get_string(s, length, table + table_size, vi, en->asset_tag, sizeof(en->asset_tag));
                }
                if (length >= 10) en->boot_up_state = s[9];
                if (length >= 11) en->power_supply_state = s[10];
                if (length >= 12) en->thermal_state = s[11];
                if (length >= 13) en->security_status = s[12];
                if (length >= 17) en->oem_defined = rd32(s + 13);
                if (length >= 18) en->height = s[17];
                if (length >= 19) en->number_of_power_cords = s[18];
                if (length >= 20) en->contained_element_count = s[19];
                if (length >= 21) en->contained_element_record_length = s[20];
                inventory->enclosure_count++;
            }
        }
        /* Type 4 */
        else if (type == 4) {
            if (inventory->processor_count < SMBIOS_MAX_PROCESSORS) {
                smbios_processor_info_t *pr = &inventory->processors[inventory->processor_count];
                for (size_t z = 0; z < sizeof(*pr); z++) ((unsigned char *)pr)[z] = 0;
                pr->present = true;
                if (length >= 5) pr->socket_designation_str = s[4];
                if (length >= 6) pr->processor_type = s[5];
                if (length >= 7) pr->processor_family = s[6];
                if (length >= 8) {
                    uint8_t vi = s[7];
                    (void)smbios_get_string(s, length, table + table_size, vi, pr->manufacturer, sizeof(pr->manufacturer));
                }
                if (length >= 16) pr->processor_id = rd64(s + 8);
                if (length >= 17) {
                    uint8_t vi = s[16];
                    (void)smbios_get_string(s, length, table + table_size, vi, pr->version, sizeof(pr->version));
                }
                if (length >= 18) pr->voltage = s[17];
                if (length >= 20) pr->external_clock_mhz = rd16(s + 18);
                if (length >= 22) pr->max_speed_mhz = rd16(s + 20);
                if (length >= 24) pr->current_speed_mhz = rd16(s + 22);
                if (length >= 25) pr->status = s[24];
                if (length >= 26) pr->processor_upgrade = s[25];
                if (length >= 28) pr->l1_cache_handle = rd16(s + 26);
                if (length >= 30) pr->l2_cache_handle = rd16(s + 28);
                if (length >= 32) pr->l3_cache_handle = rd16(s + 30);
                if (length >= 33) {
                    uint8_t vi = s[32];
                    (void)smbios_get_string(s, length, table + table_size, vi, pr->serial_number, sizeof(pr->serial_number));
                }
                if (length >= 34) {
                    uint8_t vi = s[33];
                    (void)smbios_get_string(s, length, table + table_size, vi, pr->asset_tag, sizeof(pr->asset_tag));
                }
                if (length >= 35) {
                    uint8_t vi = s[34];
                    (void)smbios_get_string(s, length, table + table_size, vi, pr->part_number, sizeof(pr->part_number));
                }
                if (length >= 36) pr->core_count = s[35];
                if (length >= 37) pr->enabled_core_count = s[36];
                if (length >= 38) pr->thread_count = s[37];
                if (length >= 40) pr->characteristics = rd16(s + 38);
                if (length >= 42) pr->processor_family2 = rd16(s + 40);
                if (length >= 44) pr->core_count_ext = rd16(s + 42);
                if (length >= 46) pr->enabled_core_count_ext = rd16(s + 44);
                if (length >= 48) pr->thread_count_ext = rd16(s + 46);
                if (length >= 49) pr->thread_enabled = s[48];

                /* reported counts */
                if (pr->core_count == 0xFF && length >= 44) pr->reported_cores = pr->core_count_ext;
                else pr->reported_cores = pr->core_count;
                if (pr->thread_count == 0xFF && length >= 48) pr->reported_threads = pr->thread_count_ext;
                else pr->reported_threads = pr->thread_count;

                inventory->processor_count++;
                inventory->cpu_socket_count++;
            }
        }
        /* Type 7 */
        else if (type == 7) {
            if (inventory->cache_count < SMBIOS_MAX_CACHES) {
                smbios_cache_info_t *ca = &inventory->caches[inventory->cache_count];
                for (size_t z = 0; z < sizeof(*ca); z++) ((unsigned char *)ca)[z] = 0;
                ca->present = true;
                ca->cache_handle = handle;
                if (length >= 5) {
                    uint8_t vi = s[4];
                    (void)smbios_get_string(s, length, table + table_size, vi, ca->socket_designation, sizeof(ca->socket_designation));
                }
                if (length >= 7) ca->configuration = rd16(s + 5);
                if (length >= 9) ca->max_cache_size = rd16(s + 7);
                if (length >= 11) ca->installed_size = rd16(s + 9);
                if (length >= 13) ca->supported_sram_type = rd16(s + 11);
                if (length >= 15) ca->current_sram_type = rd16(s + 13);
                if (length >= 16) ca->cache_speed = s[15];
                if (length >= 17) ca->error_correction_type = s[16];
                if (length >= 18) ca->system_cache_type = s[17];
                if (length >= 19) ca->associativity = s[18];
                ca->max_cache_bytes = cache_size_from_field(ca->max_cache_size);
                ca->installed_cache_bytes = cache_size_from_field(ca->installed_size);
                inventory->cache_count++;
            }
        }
        /* Type 16 */
        else if (type == 16) {
            if (inventory->array_count < SMBIOS_MAX_PHYSICAL_ARRAYS) {
                smbios_physical_memory_array_t *ar = &inventory->arrays[inventory->array_count];
                for (size_t z = 0; z < sizeof(*ar); z++) ((unsigned char *)ar)[z] = 0;
                ar->present = true;
                if (length >= 5) ar->location = s[4];
                if (length >= 6) ar->use = s[5];
                if (length >= 7) ar->memory_error_correction = s[6];
                if (length >= 11) {
                    uint32_t maxkb = rd32(s + 7);
                    if (maxkb == 0x80000000 && length >= 23) {
                        ar->extended_maximum_capacity_bytes = rd64(s + 15);
                        ar->maximum_capacity_bytes = ar->extended_maximum_capacity_bytes;
                    } else {
                        ar->maximum_capacity_bytes = (uint64_t)maxkb * 1024ULL;
                    }
                }
                if (length >= 13) ar->memory_error_info_handle = rd16(s + 11);
                if (length >= 15) ar->number_of_memory_devices = rd16(s + 13);
                inventory->array_count++;
            }
        }
        /* Type 17 */
        else if (type == 17) {
            if (inventory->memory_device_count < SMBIOS_MAX_MEMORY_DEVICES) {
                smbios_memory_device_t *md = &inventory->memory_devices[inventory->memory_device_count];
                for (size_t z = 0; z < sizeof(*md); z++) ((unsigned char *)md)[z] = 0;
                md->present = true;
                if (length >= 6) md->physical_memory_array_handle = rd16(s + 4);
                if (length >= 8) md->memory_error_info_handle = rd16(s + 6);
                if (length >= 10) md->total_width = rd16(s + 8);
                if (length >= 12) md->data_width = rd16(s + 10);
                if (length >= 14) {
                    uint16_t raw = rd16(s + 12);
                    if (raw == 0) {
                        md->size_bytes = 0;
                        md->installed = false;
                    } else if (raw == 0xFFFF) {
                        /* extended size */
                        if (length >= 32) {
                            uint32_t ext = rd32(s + 28);
                            if (ext != 0xFFFFFFFF) {
                                md->extended_size = ext;
                                md->size_bytes = (uint64_t)ext * 1024ULL * 1024ULL;
                                md->installed = (ext != 0);
                            } else {
                                md->size_bytes = 0;
                                md->installed = false;
                            }
                        } else {
                            md->size_bytes = 0;
                            md->installed = false;
                        }
                    } else if (raw & 0x8000) {
                        md->size_bytes = (uint64_t)(raw & 0x7FFF) * 1024ULL;
                        md->installed = true;
                    } else {
                        md->size_bytes = (uint64_t)raw * 1024ULL * 1024ULL;
                        md->installed = true;
                    }
                }
                if (length >= 15) md->form_factor = s[14];
                if (length >= 16) md->device_set = s[15];
                if (length >= 17) {
                    uint8_t vi = s[16];
                    (void)smbios_get_string(s, length, table + table_size, vi, md->device_locator, sizeof(md->device_locator));
                }
                if (length >= 18) {
                    uint8_t vi = s[17];
                    (void)smbios_get_string(s, length, table + table_size, vi, md->bank_locator, sizeof(md->bank_locator));
                }
                if (length >= 19) md->memory_type = s[18];
                if (length >= 21) md->type_detail = rd16(s + 19);
                if (length >= 23) md->speed_mhz = rd16(s + 21);
                if (length >= 24) {
                    uint8_t vi = s[23];
                    (void)smbios_get_string(s, length, table + table_size, vi, md->manufacturer, sizeof(md->manufacturer));
                }
                if (length >= 25) {
                    uint8_t vi = s[24];
                    (void)smbios_get_string(s, length, table + table_size, vi, md->serial_number, sizeof(md->serial_number));
                }
                if (length >= 26) {
                    uint8_t vi = s[25];
                    (void)smbios_get_string(s, length, table + table_size, vi, md->asset_tag, sizeof(md->asset_tag));
                }
                if (length >= 27) {
                    uint8_t vi = s[26];
                    (void)smbios_get_string(s, length, table + table_size, vi, md->part_number, sizeof(md->part_number));
                }
                if (length >= 28) md->attributes = s[27];
                if (length >= 30) md->configured_memory_speed_mhz = rd16(s + 28);
                if (length >= 32) md->minimum_voltage = rd16(s + 30);
                if (length >= 34) md->maximum_voltage = rd16(s + 32);
                if (length >= 36) md->configured_voltage = rd16(s + 34);
                inventory->memory_device_count++;
            }
        }
        /* Type 127 end of table */
        else if (type == 127) {
            end_found = true;
        }
        /* unknown types skipped */

        inventory->structures_parsed = struct_count;

        if (type == 127) {
            end_found = true;
            offset += struct_total;
            break;
        }

        offset += struct_total;
    }

    inventory->end_of_table_found = end_found;
    if (!end_found) return SMBIOS_ERR_MISSING_END_OF_TABLE;

    /* compute installed memory */
    smbios_result_t r = smbios_compute_installed_memory(inventory);
    if (r != SMBIOS_OK) return r;

    return SMBIOS_OK;
}

smbios_result_t smbios_compute_installed_memory(smbios_inventory_t *inventory) {
    if (inventory == NULL) return SMBIOS_ERR_NULL;
    uint64_t total = 0;
    bool overflow = false;
    for (size_t i = 0; i < inventory->memory_device_count; i++) {
        if (!inventory->memory_devices[i].installed) continue;
        uint64_t sz = inventory->memory_devices[i].size_bytes;
        if (sz > 0 && total > (0xFFFFFFFFFFFFFFFFULL - sz)) {
            overflow = true;
            /* stop accumulating? keep flag */
        } else {
            total += sz;
        }
    }
    inventory->installed_memory_bytes = total;
    inventory->installed_memory_overflow = overflow;
    if (overflow) return SMBIOS_ERR_OVERFLOW;
    return SMBIOS_OK;
}

void smbios_inventory_redact(smbios_inventory_t *inventory) {
    if (inventory == NULL) return;
    /* system */
    if (inventory->has_system) {
        for (size_t i = 0; i < sizeof(inventory->system.serial_number); i++) inventory->system.serial_number[i] = 0;
        for (int u = 0; u < 16; u++) inventory->system.uuid[u] = 0;
        inventory->system.uuid_valid = false;
    }
    /* baseboards */
    for (size_t b = 0; b < inventory->baseboard_count; b++) {
        for (size_t i = 0; i < sizeof(inventory->baseboards[b].serial_number); i++) inventory->baseboards[b].serial_number[i] = 0;
    }
    /* enclosures */
    for (size_t e = 0; e < inventory->enclosure_count; e++) {
        for (size_t i = 0; i < sizeof(inventory->enclosures[e].serial_number); i++) inventory->enclosures[e].serial_number[i] = 0;
    }
    /* processors */
    for (size_t p = 0; p < inventory->processor_count; p++) {
        for (size_t i = 0; i < sizeof(inventory->processors[p].serial_number); i++) inventory->processors[p].serial_number[i] = 0;
    }
    /* memory devices */
    for (size_t m = 0; m < inventory->memory_device_count; m++) {
        for (size_t i = 0; i < sizeof(inventory->memory_devices[m].serial_number); i++) inventory->memory_devices[m].serial_number[i] = 0;
    }
    /* bios? no serial */
    inventory->identifiers_redacted = true;
}
