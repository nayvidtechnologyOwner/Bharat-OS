#ifndef BHARAT_SMBIOS_H
#define BHARAT_SMBIOS_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Limits ---- */
#define SMBIOS_MAX_MANUFACTURER_LEN 64
#define SMBIOS_MAX_PRODUCT_LEN      64
#define SMBIOS_MAX_VERSION_LEN      64
#define SMBIOS_MAX_SERIAL_LEN       64
#define SMBIOS_MAX_ASSET_LEN        64
#define SMBIOS_MAX_PART_LEN         64
#define SMBIOS_MAX_LOCATOR_LEN      64

#define SMBIOS_MAX_PROCESSORS       16
#define SMBIOS_MAX_MEMORY_DEVICES   64
#define SMBIOS_MAX_CACHES           32
#define SMBIOS_MAX_BASEBOARDS       8
#define SMBIOS_MAX_ENCLOSURES       8
#define SMBIOS_MAX_PHYSICAL_ARRAYS  8
#define SMBIOS_MAX_STRUCTURES       512
#define SMBIOS_MAX_STRING_LEN       256

/* ---- Entry point sizes ---- */
#define SMBIOS_2X_ENTRY_SIZE 31u
#define SMBIOS_3X_ENTRY_SIZE 24u

/* ---- Result codes ---- */
typedef enum {
    SMBIOS_OK = 0,
    SMBIOS_ERR_NULL,
    SMBIOS_ERR_INVALID_SIGNATURE,
    SMBIOS_ERR_INVALID_CHECKSUM,
    SMBIOS_ERR_TRUNCATED_ENTRY_POINT,
    SMBIOS_ERR_INVALID_TABLE_ADDRESS,
    SMBIOS_ERR_INVALID_TABLE_LENGTH,
    SMBIOS_ERR_INVALID_STRUCTURE_LENGTH,
    SMBIOS_ERR_STRUCTURE_COUNT,
    SMBIOS_ERR_MALFORMED_STRUCTURE,
    SMBIOS_ERR_MISSING_DOUBLE_NUL,
    SMBIOS_ERR_INVALID_STRING_INDEX,
    SMBIOS_ERR_DUPLICATE_HANDLE,
    SMBIOS_ERR_OVERFLOW,
    SMBIOS_ERR_UNSUPPORTED_VERSION,
    SMBIOS_ERR_MISSING_END_OF_TABLE,
    SMBIOS_ERR_TOO_MANY_STRUCTURES,
    SMBIOS_ERR_UNKNOWN,
} smbios_result_t;

/* ---- Entry point kinds ---- */
typedef enum {
    SMBIOS_ENTRY_2X = 0,
    SMBIOS_ENTRY_3X = 1,
} smbios_entry_kind_t;

/* ---- Parsed entry point ---- */
typedef struct {
    smbios_entry_kind_t kind;
    uint8_t major_version;
    uint8_t minor_version;
    uint8_t docrev;          /* 3.x */
    uint8_t entry_revision;  /* 2.x */
    uint8_t bcd_revision;    /* 2.x */
    uint64_t table_address;  /* physical address as reported */
    uint32_t table_length;
    uint16_t structure_count; /* 2.x only; 0 for 3.x */
    bool is_64bit_address;    /* 3.x */
} smbios_entry_point_t;

/* ---- Structure header ---- */
typedef struct {
    uint8_t type;
    uint8_t length;
    uint16_t handle;
} smbios_structure_header_t;

/* ---- BIOS info (Type 0) ---- */
typedef struct {
    char vendor[SMBIOS_MAX_VERSION_LEN];
    char version[SMBIOS_MAX_VERSION_LEN];
    uint16_t starting_segment;
    char release_date[SMBIOS_MAX_VERSION_LEN];
    uint8_t rom_size_code;
    uint64_t rom_size_bytes;
    uint64_t characteristics;
    uint8_t characteristics_ext1;
    uint8_t characteristics_ext2;
    char firmware_revision[SMBIOS_MAX_VERSION_LEN];
    char system_revision[SMBIOS_MAX_VERSION_LEN];
    bool present;
} smbios_bios_info_t;

/* ---- System info (Type 1) ---- */
typedef struct {
    char manufacturer[SMBIOS_MAX_MANUFACTURER_LEN];
    char product_name[SMBIOS_MAX_PRODUCT_LEN];
    char version[SMBIOS_MAX_VERSION_LEN];
    char serial_number[SMBIOS_MAX_SERIAL_LEN];
    uint8_t uuid[16];
    uint8_t wake_up_type;
    char sku_number[SMBIOS_MAX_PRODUCT_LEN];
    char family[SMBIOS_MAX_PRODUCT_LEN];
    bool present;
    bool uuid_valid;
} smbios_system_info_t;

/* ---- Baseboard info (Type 2) ---- */
typedef struct {
    char manufacturer[SMBIOS_MAX_MANUFACTURER_LEN];
    char product_name[SMBIOS_MAX_PRODUCT_LEN];
    char version[SMBIOS_MAX_VERSION_LEN];
    char serial_number[SMBIOS_MAX_SERIAL_LEN];
    char asset_tag[SMBIOS_MAX_ASSET_LEN];
    char location[SMBIOS_MAX_LOCATOR_LEN];
    uint8_t feature_flags;
    uint16_t chassis_handle;
    uint8_t board_type;
    uint8_t num_contained_object_handles;
    bool present;
} smbios_baseboard_info_t;

/* ---- Enclosure (Type 3) ---- */
typedef struct {
    char manufacturer[SMBIOS_MAX_MANUFACTURER_LEN];
    uint8_t type;
    char version[SMBIOS_MAX_VERSION_LEN];
    char serial_number[SMBIOS_MAX_SERIAL_LEN];
    char asset_tag[SMBIOS_MAX_ASSET_LEN];
    uint8_t boot_up_state;
    uint8_t power_supply_state;
    uint8_t thermal_state;
    uint8_t security_status;
    uint32_t oem_defined;
    uint8_t height;
    uint8_t number_of_power_cords;
    uint8_t contained_element_count;
    uint8_t contained_element_record_length;
    bool present;
} smbios_enclosure_info_t;

/* ---- Processor (Type 4) ---- */
typedef struct {
    uint8_t socket_designation_str;
    uint8_t processor_type;
    uint8_t processor_family;
    char manufacturer[SMBIOS_MAX_MANUFACTURER_LEN];
    uint64_t processor_id;
    char version[SMBIOS_MAX_VERSION_LEN];
    uint8_t voltage;
    uint16_t external_clock_mhz;
    uint16_t max_speed_mhz;
    uint16_t current_speed_mhz;
    uint8_t status;
    uint8_t processor_upgrade;
    uint16_t l1_cache_handle;
    uint16_t l2_cache_handle;
    uint16_t l3_cache_handle;
    char serial_number[SMBIOS_MAX_SERIAL_LEN];
    char asset_tag[SMBIOS_MAX_ASSET_LEN];
    char part_number[SMBIOS_MAX_PART_LEN];
    uint8_t core_count;
    uint8_t core_count2;
    uint8_t thread_count;
    uint8_t thread_count2;
    uint16_t characteristics;
    uint16_t processor_family2;
    uint16_t core_count_ext;
    uint16_t thread_count_ext;
    uint8_t enabled_core_count;
    uint8_t enabled_core_count2;
    uint16_t enabled_core_count_ext;
    uint8_t thread_enabled;
    /* computed reported counts (prefer extended when available) */
    uint32_t reported_cores;
    uint32_t reported_threads;
    bool present;
} smbios_processor_info_t;

/* ---- Cache (Type 7) ---- */
typedef struct {
    uint16_t cache_handle;
    char socket_designation[SMBIOS_MAX_LOCATOR_LEN];
    uint16_t configuration;
    uint16_t max_cache_size;
    uint16_t installed_size;
    uint16_t supported_sram_type;
    uint16_t current_sram_type;
    uint8_t cache_speed;
    uint8_t error_correction_type;
    uint8_t system_cache_type;
    uint8_t associativity;
    /* computed bytes */
    uint64_t max_cache_bytes;
    uint64_t installed_cache_bytes;
    bool present;
} smbios_cache_info_t;

/* ---- Physical memory array (Type 16) ---- */
typedef struct {
    uint8_t location;
    uint8_t use;
    uint8_t memory_error_correction;
    uint64_t maximum_capacity_bytes;
    uint16_t memory_error_info_handle;
    uint16_t number_of_memory_devices;
    uint64_t extended_maximum_capacity_bytes;
    bool present;
} smbios_physical_memory_array_t;

/* ---- Memory device (Type 17) ---- */
typedef struct {
    uint16_t physical_memory_array_handle;
    uint16_t memory_error_info_handle;
    uint16_t total_width;
    uint16_t data_width;
    uint64_t size_bytes;
    uint8_t form_factor;
    uint8_t device_set;
    char device_locator[SMBIOS_MAX_LOCATOR_LEN];
    char bank_locator[SMBIOS_MAX_LOCATOR_LEN];
    uint8_t memory_type;
    uint16_t type_detail;
    uint16_t speed_mhz;
    char manufacturer[SMBIOS_MAX_MANUFACTURER_LEN];
    char serial_number[SMBIOS_MAX_SERIAL_LEN];
    char asset_tag[SMBIOS_MAX_ASSET_LEN];
    char part_number[SMBIOS_MAX_PART_LEN];
    uint8_t attributes;
    uint32_t extended_size;
    uint16_t configured_memory_speed_mhz;
    uint16_t minimum_voltage;
    uint16_t maximum_voltage;
    uint16_t configured_voltage;
    bool present;
    bool installed; /* size != 0 and not unknown */
} smbios_memory_device_t;

/* ---- Inventory container ---- */
typedef struct {
    smbios_entry_kind_t entry_kind;
    uint8_t smbios_major;
    uint8_t smbios_minor;

    smbios_bios_info_t bios;
    bool has_bios;

    smbios_system_info_t system;
    bool has_system;

    smbios_baseboard_info_t baseboards[SMBIOS_MAX_BASEBOARDS];
    size_t baseboard_count;

    smbios_enclosure_info_t enclosures[SMBIOS_MAX_ENCLOSURES];
    size_t enclosure_count;

    smbios_processor_info_t processors[SMBIOS_MAX_PROCESSORS];
    size_t processor_count;

    smbios_cache_info_t caches[SMBIOS_MAX_CACHES];
    size_t cache_count;

    smbios_physical_memory_array_t arrays[SMBIOS_MAX_PHYSICAL_ARRAYS];
    size_t array_count;

    smbios_memory_device_t memory_devices[SMBIOS_MAX_MEMORY_DEVICES];
    size_t memory_device_count;

    /* totals */
    uint64_t installed_memory_bytes;
    bool installed_memory_overflow;

    uint16_t cpu_socket_count;

    /* duplicate handle tracking */
    bool duplicate_handle_found;
    uint16_t duplicate_handle;

    /* identifiers redacted flag */
    bool identifiers_redacted;

    /* structure count parsed */
    uint32_t structures_parsed;
    bool end_of_table_found;
} smbios_inventory_t;

/* ---- API ---- */

/* Parse an SMBIOS entry point (2.x or 3.x) from a caller-owned buffer. */
smbios_result_t smbios_parse_entry_point(const uint8_t *buffer, size_t buffer_size,
                                          smbios_entry_point_t *out);

/* Parse the structure table described by entry from a caller-owned buffer. */
smbios_result_t smbios_parse_table(const uint8_t *table, size_t table_size,
                                    const smbios_entry_point_t *entry,
                                    smbios_inventory_t *inventory);

/* Redact identifiers (serial numbers, UUIDs) in place. */
void smbios_inventory_redact(smbios_inventory_t *inventory);

/* Compute installed memory total from memory devices; sets overflow flag. */
smbios_result_t smbios_compute_installed_memory(smbios_inventory_t *inventory);

/* Decode a string from a structure's string table given 1-based index.
   Returns NULL if index is 0 or invalid. Writes into caller buffer. */
smbios_result_t smbios_get_string(const uint8_t *structure, uint8_t structure_length,
                                   const uint8_t *table_end,
                                   uint8_t string_index,
                                   char *out, size_t out_size);

/* Helper: validate table bounds for a structure at given offset. */
/* (internal-ish but exposed for tests) */

#ifdef __cplusplus
}
#endif

#endif /* BHARAT_SMBIOS_H */
