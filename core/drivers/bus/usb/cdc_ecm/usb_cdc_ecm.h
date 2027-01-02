// SPDX-License-Identifier: MIT
#ifndef BHARAT_DRIVER_USB_CDC_ECM_H
#define BHARAT_DRIVER_USB_CDC_ECM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "usb_descriptor.h"
#include "usb_transport.h"

#ifdef __cplusplus
extern "C" {
#endif

/* USB class triple for CDC Ethernet control (communication) interface. */
#define BH_USB_CDC_ECM_CLASS_CDC 0x02u
#define BH_USB_CDC_ECM_SUBCLASS_ECM 0x06u
#define BH_USB_CDC_ECM_SUBCLASS_NCM 0x0Du
#define BH_USB_CDC_ECM_CLASS_DATA 0x0Au

#define BH_USB_CDC_ECM_DESC_TYPE_CS_INTERFACE 0x24u

/* Functional descriptor subtypes. */
#define BH_USB_CDC_ECM_FD_SUBTYPE_HEADER 0x00u
#define BH_USB_CDC_ECM_FD_SUBTYPE_UNION 0x06u
#define BH_USB_CDC_ECM_FD_SUBTYPE_ETHERNET 0x0Fu

/* Class-specific control requests (CDC ECM). */
#define BH_USB_CDC_ECM_REQ_SET_ETHERNET_MULTICAST_FILTERS 0x40u
#define BH_USB_CDC_ECM_REQ_SET_ETHERNET_POWER_MGMT_PATTERN 0x41u
#define BH_USB_CDC_ECM_REQ_GET_ETHERNET_POWER_MGMT_PATTERN 0x42u
#define BH_USB_CDC_ECM_REQ_SET_ETHERNET_PACKET_FILTER 0x43u
#define BH_USB_CDC_ECM_REQ_GET_ETHERNET_STATISTIC 0x44u

/* NCM class-specific requests. */
#define BH_USB_CDC_ECM_REQ_NCM_GET_NTB_PARAMETERS 0x80u
#define BH_USB_CDC_ECM_REQ_NCM_SET_NTB_FORMAT 0x84u
#define BH_USB_CDC_ECM_REQ_NCM_SET_NTB_INPUT_SIZE 0x86u

/* CDC notifications. */
#define BH_USB_CDC_ECM_NOTIFY_NETWORK_CONNECTION 0x00u
#define BH_USB_CDC_ECM_NOTIFY_RESPONSE_AVAILABLE 0x01u
#define BH_USB_CDC_ECM_NOTIFY_CONNECTION_SPEED_CHANGE 0x2Au

/* Ethernet packet filter bits. */
#define BH_USB_CDC_ECM_PACKET_TYPE_PROMISCUOUS 0x0001u
#define BH_USB_CDC_ECM_PACKET_TYPE_ALL_MULTICAST 0x0002u
#define BH_USB_CDC_ECM_PACKET_TYPE_DIRECTED 0x0004u
#define BH_USB_CDC_ECM_PACKET_TYPE_BROADCAST 0x0008u
#define BH_USB_CDC_ECM_PACKET_TYPE_MULTICAST 0x0010u

/* NCM constants. */
#define BH_USB_CDC_ECM_NTH16_SIGNATURE 0x484D434Eu
#define BH_USB_CDC_ECM_NTH16_HEADER_LENGTH 12u
#define BH_USB_CDC_ECM_NDP16_SIGNATURE_NOCRC 0x304D434Eu
#define BH_USB_CDC_ECM_NDP16_SIGNATURE_CRC 0x314D434Eu
#define BH_USB_CDC_ECM_NCM_NTB_FORMAT_NTB16 0u
#define BH_USB_CDC_ECM_NCM_NTB_FORMAT_NTB32 1u

/* Resource limits. */
#ifndef BH_USB_CDC_ECM_MAX_TRANSFER_BYTES
#define BH_USB_CDC_ECM_MAX_TRANSFER_BYTES 65536u
#endif
#ifndef BH_USB_CDC_ECM_MAX_FRAME_SIZE
#define BH_USB_CDC_ECM_MAX_FRAME_SIZE 1536u
#endif
#ifndef BH_USB_CDC_ECM_TX_QUEUE_DEPTH
#define BH_USB_CDC_ECM_TX_QUEUE_DEPTH 16u
#endif
#ifndef BH_USB_CDC_ECM_RX_QUEUE_DEPTH
#define BH_USB_CDC_ECM_RX_QUEUE_DEPTH 16u
#endif
#ifndef BH_USB_CDC_ECM_MAX_DEVICES
#define BH_USB_CDC_ECM_MAX_DEVICES 8u
#endif
#ifndef BH_USB_CDC_ECM_NCM_MAX_DATAGRAMS
#define BH_USB_CDC_ECM_NCM_MAX_DATAGRAMS 32u
#endif
#ifndef BH_USB_CDC_ECM_NCM_MAX_BLOCK_SIZE
#define BH_USB_CDC_ECM_NCM_MAX_BLOCK_SIZE 65536u
#endif

typedef enum {
    BH_USB_CDC_ECM_STATUS_OK = 0,
    BH_USB_CDC_ECM_STATUS_IN_PROGRESS = 1,

    BH_USB_CDC_ECM_ERR_INVALID_ARG = -1,
    BH_USB_CDC_ECM_ERR_DESCRIPTOR = -2,
    BH_USB_CDC_ECM_ERR_NO_INTERFACE = -3,
    BH_USB_CDC_ECM_ERR_UNSUPPORTED_CLASS = -4,
    BH_USB_CDC_ECM_ERR_UNSUPPORTED_SUBCLASS = -5,
    BH_USB_CDC_ECM_ERR_UNSUPPORTED_PROTOCOL = -6,
    BH_USB_CDC_ECM_ERR_INVALID_ALT_SETTING = -7,
    BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT = -8,
    BH_USB_CDC_ECM_ERR_INVALID_FUNCTIONAL_DESC = -9,
    BH_USB_CDC_ECM_ERR_NO_ASSOCIATION = -10,
    BH_USB_CDC_ECM_ERR_NO_SPACE = -11,
    BH_USB_CDC_ECM_ERR_OVERFLOW = -12,
    BH_USB_CDC_ECM_ERR_BAD_STATE = -13,
    BH_USB_CDC_ECM_ERR_PROTOCOL = -14,
    BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION = -15,
    BH_USB_CDC_ECM_ERR_TIMEOUT = -16,
    BH_USB_CDC_ECM_ERR_CANCELLED = -17,
    BH_USB_CDC_ECM_ERR_STALLED = -18,
    BH_USB_CDC_ECM_ERR_DISCONNECTED = -19,
    BH_USB_CDC_ECM_ERR_RESET = -20,
    BH_USB_CDC_ECM_ERR_IO = -21,
    BH_USB_CDC_ECM_ERR_NO_DEVICE = -22,
    BH_USB_CDC_ECM_ERR_STALE = -23,
    BH_USB_CDC_ECM_ERR_UNSUPPORTED = -24,
    BH_USB_CDC_ECM_ERR_INCOMPLETE = -25,
    BH_USB_CDC_ECM_ERR_BAD_MAC = -26,
    BH_USB_CDC_ECM_ERR_BAD_FRAME = -27,
    BH_USB_CDC_ECM_ERR_BAD_NTB = -28,
    BH_USB_CDC_ECM_ERR_BAD_OFFSET = -29,
    BH_USB_CDC_ECM_ERR_OVERLAP = -30,
    BH_USB_CDC_ECM_ERR_BAD_CHAIN = -31,
    BH_USB_CDC_ECM_ERR_TOO_MANY_DATAGRAMS = -32,
    BH_USB_CDC_ECM_ERR_BACKPRESSURE = -33,
    BH_USB_CDC_ECM_ERR_BUSY = -34
} bh_usb_cdc_ecm_status_t;

const char *bh_usb_cdc_ecm_status_string(bh_usb_cdc_ecm_status_t status);

/* LE helpers. */
static inline uint16_t bh_usb_cdc_ecm_read_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}
static inline uint32_t bh_usb_cdc_ecm_read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline void bh_usb_cdc_ecm_write_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}
static inline void bh_usb_cdc_ecm_write_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

/* Ethernet functional descriptor parsed result. */
typedef struct {
    uint8_t i_mac_address;
    uint32_t bm_ethernet_statistics;
    uint16_t w_max_segment_size;
    uint16_t w_number_mc_filters;
    uint8_t b_number_power_filters;
} bh_usb_cdc_ecm_ethernet_fd_t;

/* NCM NTB parameters (subset). */
typedef struct {
    uint32_t dw_ntb_in_max_size;
    uint32_t dw_ntb_out_max_size;
    uint16_t w_ndp_in_divisor;
    uint16_t w_ndp_in_payload_remainder;
    uint16_t w_ndp_in_alignment;
    uint16_t w_reserved;
    uint32_t dw_ndp_out_divisor;
    uint32_t dw_ndp_out_payload_remainder;
    uint32_t dw_ndp_out_alignment;
    uint16_t w_ntb_out_max_datagrams;
} bh_usb_cdc_ecm_ncm_ntb_params_t;

/* NTH16 header. */
typedef struct {
    uint32_t dw_signature;
    uint16_t w_header_length;
    uint16_t w_sequence;
    uint16_t w_block_length;
    uint16_t w_ndp_index;
} bh_usb_cdc_ecm_nth16_t;

/* NDP16 entry. */
typedef struct {
    uint16_t w_datagram_index;
    uint16_t w_datagram_length;
} bh_usb_cdc_ecm_ndp16_entry_t;

/* NDP16 view (parsed). */
typedef struct {
    uint32_t dw_signature;
    uint16_t w_length;
    uint16_t w_next_ndp_index;
    uint16_t entry_count; /* number of real entries (excluding terminator) */
    bh_usb_cdc_ecm_ndp16_entry_t entries[BH_USB_CDC_ECM_NCM_MAX_DATAGRAMS];
} bh_usb_cdc_ecm_ndp16_t;

/* Parsed datagram view (offset/length into NTB buffer). */
typedef struct {
    uint32_t offset;
    uint32_t length;
} bh_usb_cdc_ecm_datagram_t;

/* NTB parse result. */
typedef struct {
    bh_usb_cdc_ecm_nth16_t nth;
    uint16_t ndp_count; /* number of NDPs followed */
    uint16_t datagram_count;
    bh_usb_cdc_ecm_datagram_t datagrams[BH_USB_CDC_ECM_NCM_MAX_DATAGRAMS];
    uint32_t total_block_length;
} bh_usb_cdc_ecm_ntb_parse_result_t;

/* Frame descriptor for adapter. */
typedef struct {
    const uint8_t *data;
    uint32_t length;
} bh_usb_cdc_ecm_frame_view_t;

/* Transport ops (bulk + now). */
typedef struct {
    uint64_t transaction_id;
    uint8_t endpoint_address;
    bh_usb_dir_t direction;
    bh_usb_cdc_ecm_status_t status;
    size_t bytes_transferred;
    size_t length;
    size_t requested_length;
    uint32_t generation;
} bh_usb_cdc_ecm_completion_t;

typedef struct {
    uint8_t endpoint_address;
    bh_usb_dir_t direction;
    const uint8_t *out_data;
    uint8_t *in_data;
    size_t length;
} bh_usb_cdc_ecm_bulk_request_t;

typedef struct {
    bh_usb_cdc_ecm_status_t (*submit_bulk)(void *ctx, const bh_usb_cdc_ecm_bulk_request_t *req,
                                          uint64_t txn_id, size_t *out_transferred);
    bh_usb_cdc_ecm_status_t (*cancel)(void *ctx, uint64_t txn_id);
    bh_usb_cdc_ecm_status_t (*reset_endpoint)(void *ctx, uint8_t ep);
    uint64_t (*now_ns)(void *ctx);
} bh_usb_cdc_ecm_transport_ops_t;

typedef enum {
    BH_USB_CDC_ECM_TRANSFER_IDLE = 0,
    BH_USB_CDC_ECM_TRANSFER_SUBMITTED,
    BH_USB_CDC_ECM_TRANSFER_IN_PROGRESS,
    BH_USB_CDC_ECM_TRANSFER_CANCEL_PENDING,
    BH_USB_CDC_ECM_TRANSFER_COMPLETED,
    BH_USB_CDC_ECM_TRANSFER_CANCELLED,
    BH_USB_CDC_ECM_TRANSFER_FAILED,
    BH_USB_CDC_ECM_TRANSFER_RETIRING
} bh_usb_cdc_ecm_transfer_state_t;

/* Device engine. */
typedef struct {
    uint8_t comm_iface;
    uint8_t data_iface;
    bh_usb_endpoint_desc_t bulk_in;
    bh_usb_endpoint_desc_t bulk_out;
    bh_usb_endpoint_desc_t intr_in;

    uint8_t mac[6];
    bool mac_valid;
    uint32_t max_segment_size;
    uint16_t packet_filter;

    uint8_t *tx_stage;
    size_t tx_stage_cap;
    uint8_t *rx_stage;
    size_t rx_stage_cap;

    /* Simple byte ring for queued rx frames? We track one in-flight tx/rx. */
    bool connected;
    uint32_t generation;

    const bh_usb_cdc_ecm_transport_ops_t *transport;
    void *transport_ctx;

    bool tx_busy;
    bh_usb_cdc_ecm_transfer_state_t tx_state;
    uint64_t tx_txn;
    uint32_t tx_gen;
    size_t tx_stage_len;
    size_t tx_req_len;
    uint64_t tx_txn_counter;
    uint64_t tx_deadline;
    bool tx_has_deadline;
    bool tx_cancellation_failed;

    bool rx_busy;
    bh_usb_cdc_ecm_transfer_state_t rx_state;
    uint64_t rx_txn;
    uint32_t rx_gen;
    size_t rx_req_len;
    uint64_t rx_txn_counter;
    uint64_t rx_deadline;
    bool rx_has_deadline;
    bool rx_cancellation_failed;

    void (*rx_callback)(void *ctx, const uint8_t *data, size_t len);
    void *rx_callback_ctx;

    uint32_t ip_mtu;

    uint64_t timeout_ns;

    /* Link state */
    bool link_up;
    uint32_t up_speed_bps;
    uint32_t down_speed_bps;

    /* stats */
    uint64_t tx_packets;
    uint64_t rx_packets;
    uint64_t tx_bytes;
    uint64_t rx_bytes;
    uint64_t tx_errors;
    uint64_t rx_errors;
    uint64_t tx_dropped;
    uint64_t rx_dropped;
    uint64_t stalls;
} bh_usb_cdc_ecm_device_t;

typedef struct {
    uint8_t comm_iface;
    uint8_t data_iface;
    bh_usb_endpoint_desc_t bulk_in;
    bh_usb_endpoint_desc_t bulk_out;
    bh_usb_endpoint_desc_t intr_in;
    uint8_t *tx_stage;
    size_t tx_stage_cap;
    uint8_t *rx_stage;
    size_t rx_stage_cap;
    uint64_t timeout_ns;
    uint32_t max_segment_size;
} bh_usb_cdc_ecm_device_config_t;

/* Status string. */
const char *bh_usb_cdc_ecm_status_string(bh_usb_cdc_ecm_status_t status);

/* Ethernet functional descriptor parsing. */
bh_usb_desc_status_t bh_usb_cdc_ecm_parse_ethernet_fd(
    const uint8_t *buf, size_t len, bh_usb_cdc_ecm_ethernet_fd_t *out);

/* Interface discovery. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_find_interface(
    const uint8_t *config_buf, size_t len,
    uint8_t *out_comm_iface, uint8_t *out_data_iface,
    bh_usb_endpoint_desc_t *out_bulk_in,
    bh_usb_endpoint_desc_t *out_bulk_out,
    bh_usb_endpoint_desc_t *out_intr_in,
    bh_usb_cdc_ecm_ethernet_fd_t *out_eth_fd);

/* MAC address string descriptor decoding. iMAC index points to string descriptor buf. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_decode_mac_string(
    const uint8_t *str_desc_buf, size_t str_desc_len, uint8_t *out_mac);

/* Endpoint validation. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_bulk_endpoint(const bh_usb_endpoint_desc_t *ep);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_interrupt_endpoint(const bh_usb_endpoint_desc_t *ep);

/* Alt setting selection helper: validate alt setting number. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_select_alt_setting(uint8_t alt_setting);

/* Packet filter setup builder. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_make_set_packet_filter_setup(
    uint8_t interface_number, uint16_t filter_mask, bh_usb_setup_packet_t *out);

/* NCM request setup builders. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_make_ncm_set_ntb_format_setup(
    uint8_t interface_number, uint16_t format, bh_usb_setup_packet_t *out);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_make_ncm_set_ntb_input_size_setup(
    uint8_t interface_number, uint32_t size, bh_usb_setup_packet_t *out);

/* Notification parsing. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_parse_network_connection_notification(
    const uint8_t *data, size_t len, uint8_t interface_number, bool *out_connected);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_parse_connection_speed_notification(
    const uint8_t *data, size_t len, uint8_t interface_number,
    uint32_t *out_down_bps, uint32_t *out_up_bps);

/* NCM NTB parameters encode/decode (28 bytes). */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_ncm_ntb_params_decode(
    const uint8_t *data, size_t len, bh_usb_cdc_ecm_ncm_ntb_params_t *out);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_ncm_ntb_params_encode(
    const bh_usb_cdc_ecm_ncm_ntb_params_t *p, uint8_t *out, size_t len);

/* NCM NTB16 codec. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_nth16_decode(
    const uint8_t *buf, size_t len, bh_usb_cdc_ecm_nth16_t *out);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_nth16_encode(
    const bh_usb_cdc_ecm_nth16_t *h, uint8_t *out, size_t len);

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_ndp16_decode(
    const uint8_t *buf, size_t len, bh_usb_cdc_ecm_ndp16_t *out);

/* Validate and parse full NTB structure. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_parse_ntb16(
    const uint8_t *buf, size_t buf_len, uint32_t max_block_size,
    bh_usb_cdc_ecm_ntb_parse_result_t *out);

/* Build an NTB16 with multiple datagrams. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_build_ntb16(
    uint8_t *buf, size_t buf_cap, uint16_t sequence,
    const uint8_t *const *frames, const uint32_t *frame_lens, uint32_t frame_count,
    uint32_t max_block_size, size_t *out_len);

/* Device engine. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_init(
    bh_usb_cdc_ecm_device_t *dev,
    const bh_usb_cdc_ecm_device_config_t *cfg,
    const bh_usb_cdc_ecm_transport_ops_t *transport,
    void *transport_ctx);

void bh_usb_cdc_ecm_device_connect(bh_usb_cdc_ecm_device_t *dev);
void bh_usb_cdc_ecm_device_disconnect(bh_usb_cdc_ecm_device_t *dev);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_reset(bh_usb_cdc_ecm_device_t *dev);

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_set_mac(bh_usb_cdc_ecm_device_t *dev, const uint8_t mac[6]);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_set_max_frame_size(bh_usb_cdc_ecm_device_t *dev, uint32_t size);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_set_packet_filter(bh_usb_cdc_ecm_device_t *dev, uint16_t filter);

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_update_network_connection(
    bh_usb_cdc_ecm_device_t *dev, bool connected);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_update_connection_speed(
    bh_usb_cdc_ecm_device_t *dev, uint32_t down_bps, uint32_t up_bps);

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_send_frame(
    bh_usb_cdc_ecm_device_t *dev, const uint8_t *frame, size_t len, uint64_t *out_txn_id);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_rx_request(
    bh_usb_cdc_ecm_device_t *dev, size_t len, uint64_t *out_txn_id);

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_on_completion(
    bh_usb_cdc_ecm_device_t *dev, const bh_usb_cdc_ecm_completion_t *comp);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_tick(
    bh_usb_cdc_ecm_device_t *dev, uint64_t now_ns);



/* Transfer state access. */
bh_usb_cdc_ecm_transfer_state_t bh_usb_cdc_ecm_device_tx_state(const bh_usb_cdc_ecm_device_t *dev);
bh_usb_cdc_ecm_transfer_state_t bh_usb_cdc_ecm_device_rx_state(const bh_usb_cdc_ecm_device_t *dev);

/* RX callback registration for receive frame delivery. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_set_rx_callback(
    bh_usb_cdc_ecm_device_t *dev,
    void (*cb)(void *ctx, const uint8_t *data, size_t len),
    void *ctx);

/* Ethernet validation helpers. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_mac_address(const uint8_t mac[6]);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_ethernet_frame_size(size_t len);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_ethernet_mtu(uint32_t mtu);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_mac(const uint8_t mac[6]);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_frame_length(size_t len);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_frame(size_t len);

/* NCM params validation. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_ncm_ntb_params_validate(
    const bh_usb_cdc_ecm_ncm_ntb_params_t *p);

/* NTB32/CRC explicit rejection helpers. */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_ncm_reject_ntb32(uint16_t format);

/* Manager. */
typedef struct {
    bh_usb_cdc_ecm_device_t *devices[BH_USB_CDC_ECM_MAX_DEVICES];
    uint8_t count;
} bh_usb_cdc_ecm_manager_t;

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_manager_init(bh_usb_cdc_ecm_manager_t *mgr);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_manager_add(bh_usb_cdc_ecm_manager_t *mgr, bh_usb_cdc_ecm_device_t *dev);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_manager_remove(bh_usb_cdc_ecm_manager_t *mgr, bh_usb_cdc_ecm_device_t *dev);

#ifdef __cplusplus
}
#endif

#endif /* BHARAT_DRIVER_USB_CDC_ECM_H */
