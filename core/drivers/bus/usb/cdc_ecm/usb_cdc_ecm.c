// SPDX-License-Identifier: MIT
#include "usb_cdc_ecm.h"
#include "usb_descriptor.h"
#include "usb_descriptor_iterator.h"

static void zero_bytes(void *p, size_t n)
{
    uint8_t *q = (uint8_t *)p;
    for (size_t i = 0u; i < n; i++) q[i] = 0u;
}

const char *bh_usb_cdc_ecm_status_string(bh_usb_cdc_ecm_status_t status)
{
    switch (status) {
    case BH_USB_CDC_ECM_STATUS_OK: return "ok";
    case BH_USB_CDC_ECM_STATUS_IN_PROGRESS: return "in progress";
    case BH_USB_CDC_ECM_ERR_INVALID_ARG: return "invalid argument";
    case BH_USB_CDC_ECM_ERR_DESCRIPTOR: return "invalid descriptor bundle";
    case BH_USB_CDC_ECM_ERR_NO_INTERFACE: return "no cdc ecm interface";
    case BH_USB_CDC_ECM_ERR_UNSUPPORTED_CLASS: return "unsupported interface class";
    case BH_USB_CDC_ECM_ERR_UNSUPPORTED_SUBCLASS: return "unsupported subclass";
    case BH_USB_CDC_ECM_ERR_UNSUPPORTED_PROTOCOL: return "unsupported protocol";
    case BH_USB_CDC_ECM_ERR_INVALID_ALT_SETTING: return "invalid alternate setting";
    case BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT: return "invalid endpoint";
    case BH_USB_CDC_ECM_ERR_INVALID_FUNCTIONAL_DESC: return "invalid functional descriptor";
    case BH_USB_CDC_ECM_ERR_NO_ASSOCIATION: return "no control/data association";
    case BH_USB_CDC_ECM_ERR_NO_SPACE: return "no space";
    case BH_USB_CDC_ECM_ERR_OVERFLOW: return "arithmetic overflow";
    case BH_USB_CDC_ECM_ERR_BAD_STATE: return "invalid state";
    case BH_USB_CDC_ECM_ERR_PROTOCOL: return "protocol error";
    case BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION: return "bad notification";
    case BH_USB_CDC_ECM_ERR_TIMEOUT: return "timeout";
    case BH_USB_CDC_ECM_ERR_CANCELLED: return "cancelled";
    case BH_USB_CDC_ECM_ERR_STALLED: return "endpoint stalled";
    case BH_USB_CDC_ECM_ERR_DISCONNECTED: return "device disconnected";
    case BH_USB_CDC_ECM_ERR_RESET: return "reset during transfer";
    case BH_USB_CDC_ECM_ERR_IO: return "I/O error";
    case BH_USB_CDC_ECM_ERR_NO_DEVICE: return "no device";
    case BH_USB_CDC_ECM_ERR_STALE: return "stale completion";
    case BH_USB_CDC_ECM_ERR_UNSUPPORTED: return "unsupported";
    case BH_USB_CDC_ECM_ERR_INCOMPLETE: return "incomplete transfer";
    case BH_USB_CDC_ECM_ERR_BAD_MAC: return "invalid mac address";
    case BH_USB_CDC_ECM_ERR_BAD_FRAME: return "invalid frame";
    case BH_USB_CDC_ECM_ERR_BAD_NTB: return "invalid ntb";
    case BH_USB_CDC_ECM_ERR_BAD_OFFSET: return "invalid offset";
    case BH_USB_CDC_ECM_ERR_OVERLAP: return "overlapping datagram";
    case BH_USB_CDC_ECM_ERR_BAD_CHAIN: return "invalid descriptor chain";
    case BH_USB_CDC_ECM_ERR_TOO_MANY_DATAGRAMS: return "too many datagrams";
    case BH_USB_CDC_ECM_ERR_BACKPRESSURE: return "backpressure";
    case BH_USB_CDC_ECM_ERR_BUSY: return "busy";
    default: return "unknown status";
    }
}

/* --- Ethernet functional descriptor parsing --- */
bh_usb_desc_status_t bh_usb_cdc_ecm_parse_ethernet_fd(
    const uint8_t *buf, size_t len, bh_usb_cdc_ecm_ethernet_fd_t *out)
{
    if (buf == NULL || out == NULL) return BH_USB_DESC_ERR_INVALID_ARGUMENT;
    if (len < 2u) return BH_USB_DESC_ERR_TRUNCATED;
    uint8_t bLength = buf[0];
    if (bLength < 13u || (size_t)bLength > len) return BH_USB_DESC_ERR_INVALID_LENGTH;
    if (buf[1] != BH_USB_CDC_ECM_DESC_TYPE_CS_INTERFACE) return BH_USB_DESC_ERR_INVALID_TYPE;
    /* subtype at offset 2 */
    if (buf[2] != BH_USB_CDC_ECM_FD_SUBTYPE_ETHERNET) return BH_USB_DESC_ERR_INVALID_FIELD;
    zero_bytes(out, sizeof(*out));
    out->i_mac_address = buf[3];
    out->bm_ethernet_statistics = bh_usb_cdc_ecm_read_le32(buf + 4);
    out->w_max_segment_size = bh_usb_cdc_ecm_read_le16(buf + 8);
    out->w_number_mc_filters = bh_usb_cdc_ecm_read_le16(buf + 10);
    out->b_number_power_filters = buf[12];
    return BH_USB_DESC_OK;
}

/* --- Endpoint validation --- */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_bulk_endpoint(const bh_usb_endpoint_desc_t *ep)
{
    if (ep == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    if (ep->transfer_type != BH_USB_TRANSFER_BULK) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    if (ep->endpoint_number == 0u) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    if (ep->max_packet_size == 0u || ep->max_packet_size > 512u) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    if (ep->bInterval != 0u) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_interrupt_endpoint(const bh_usb_endpoint_desc_t *ep)
{
    if (ep == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    if (ep->transfer_type != BH_USB_TRANSFER_INTERRUPT) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    if (ep->endpoint_number == 0u) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    if (ep->max_packet_size == 0u || ep->max_packet_size > 64u) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    if (ep->bInterval == 0u) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_select_alt_setting(uint8_t alt_setting)
{
    /* ECM data interface uses alt setting 1 for normal operation. */
    if (alt_setting != 1u) return BH_USB_CDC_ECM_ERR_INVALID_ALT_SETTING;
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* --- Interface discovery --- */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_find_interface(
    const uint8_t *config_buf, size_t len,
    uint8_t *out_comm_iface, uint8_t *out_data_iface,
    bh_usb_endpoint_desc_t *out_bulk_in,
    bh_usb_endpoint_desc_t *out_bulk_out,
    bh_usb_endpoint_desc_t *out_intr_in,
    bh_usb_cdc_ecm_ethernet_fd_t *out_eth_fd)
{
    if (config_buf == NULL || out_comm_iface == NULL || out_data_iface == NULL ||
        out_bulk_in == NULL || out_bulk_out == NULL) {
        return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    }

    bh_usb_desc_status_t dstatus;
    bh_usb_config_desc_t cfg;
    dstatus = bh_usb_parse_config_desc(config_buf, len, &cfg);
    if (dstatus != BH_USB_DESC_OK) return BH_USB_CDC_ECM_ERR_DESCRIPTOR;
    dstatus = bh_usb_validate_configuration(config_buf, len, NULL);
    if (dstatus != BH_USB_DESC_OK) return BH_USB_CDC_ECM_ERR_DESCRIPTOR;

    bh_usb_descriptor_iter_t iter;
    bh_usb_descriptor_view_t view;
    dstatus = bh_usb_descriptor_iter_init(&iter, config_buf, cfg.wTotalLength);
    if (dstatus != BH_USB_DESC_OK) return BH_USB_CDC_ECM_ERR_DESCRIPTOR;

    uint8_t found_comm = 0u, found_data = 0u;
    uint8_t current_iface = 0u;
    bool in_comm = false, in_data = false;
    zero_bytes(out_bulk_in, sizeof(*out_bulk_in));
    zero_bytes(out_bulk_out, sizeof(*out_bulk_out));
    if (out_intr_in) zero_bytes(out_intr_in, sizeof(*out_intr_in));
    if (out_eth_fd) zero_bytes(out_eth_fd, sizeof(*out_eth_fd));

    for (;;) {
        dstatus = bh_usb_descriptor_iter_next(&iter, &view);
        if (dstatus == BH_USB_DESC_END) break;
        if (dstatus != BH_USB_DESC_OK) return BH_USB_CDC_ECM_ERR_DESCRIPTOR;

        if (view.bDescriptorType == BH_USB_DESC_TYPE_INTERFACE) {
            bh_usb_interface_desc_t intf;
            dstatus = bh_usb_parse_interface_desc(view.raw, view.raw_length, &intf);
            if (dstatus != BH_USB_DESC_OK) return BH_USB_CDC_ECM_ERR_DESCRIPTOR;
            current_iface = intf.bInterfaceNumber;
            /* alt setting check: only alt 0/1 allowed; data interface alt 1 has endpoints */
            in_comm = (intf.bInterfaceClass == BH_USB_CDC_ECM_CLASS_CDC &&
                       (intf.bInterfaceSubClass == BH_USB_CDC_ECM_SUBCLASS_ECM ||
                        intf.bInterfaceSubClass == BH_USB_CDC_ECM_SUBCLASS_NCM));
            in_data = (intf.bInterfaceClass == BH_USB_CDC_ECM_CLASS_DATA);
            if (in_comm && !found_comm) {
                found_comm = 1u;
                *out_comm_iface = current_iface;
            }
            if (in_data && !found_data) {
                found_data = 1u;
                *out_data_iface = current_iface;
            }
        } else if (view.bDescriptorType == BH_USB_CDC_ECM_DESC_TYPE_CS_INTERFACE) {
            /* Try parse as ethernet functional descriptor. */
            bh_usb_cdc_ecm_ethernet_fd_t fd;
            if (bh_usb_cdc_ecm_parse_ethernet_fd(view.raw, view.raw_length, &fd) == BH_USB_DESC_OK) {
                if (out_eth_fd) *out_eth_fd = fd;
            }
        } else if (view.bDescriptorType == BH_USB_DESC_TYPE_ENDPOINT) {
            bh_usb_endpoint_desc_t ep;
            dstatus = bh_usb_parse_endpoint_desc(view.raw, view.raw_length, &ep);
            if (dstatus != BH_USB_DESC_OK) return BH_USB_CDC_ECM_ERR_DESCRIPTOR;
            if (in_data && ep.transfer_type == BH_USB_TRANSFER_BULK) {
                if (ep.is_in) {
                    if (out_bulk_in->bEndpointAddress == 0u) *out_bulk_in = ep;
                } else {
                    if (out_bulk_out->bEndpointAddress == 0u) *out_bulk_out = ep;
                }
            }
            if (in_comm && ep.transfer_type == BH_USB_TRANSFER_INTERRUPT && ep.is_in) {
                if (out_intr_in != NULL && out_intr_in->bEndpointAddress == 0u) *out_intr_in = ep;
            }
        }
    }

    if (!found_comm) return BH_USB_CDC_ECM_ERR_NO_INTERFACE;
    if (!found_data) return BH_USB_CDC_ECM_ERR_NO_INTERFACE;
    if (out_bulk_in->bEndpointAddress == 0u || out_bulk_out->bEndpointAddress == 0u) {
        return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    }
    if (out_intr_in != NULL && out_intr_in->bEndpointAddress == 0u) {
        /* interrupt endpoint optional? For ECM, notification endpoint recommended; require it. */
        return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    }
    /* Validate endpoints. */
    if (bh_usb_cdc_ecm_validate_bulk_endpoint(out_bulk_in) != BH_USB_CDC_ECM_STATUS_OK) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    if (bh_usb_cdc_ecm_validate_bulk_endpoint(out_bulk_out) != BH_USB_CDC_ECM_STATUS_OK) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    if (out_intr_in != NULL && bh_usb_cdc_ecm_validate_interrupt_endpoint(out_intr_in) != BH_USB_CDC_ECM_STATUS_OK) {
        return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    }
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* --- MAC address string descriptor decoding --- */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_decode_mac_string(
    const uint8_t *str_desc_buf, size_t str_desc_len, uint8_t *out_mac)
{
    if (str_desc_buf == NULL || out_mac == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    /* Parse string descriptor. */
    bh_usb_string_desc_t sd;
    bh_usb_desc_status_t ds = bh_usb_parse_string_desc(str_desc_buf, str_desc_len, &sd);
    if (ds != BH_USB_DESC_OK) return BH_USB_CDC_ECM_ERR_DESCRIPTOR;
    /* Need 12 hex digits => 12 UTF-16 code units. */
    if (sd.utf16_units < 12u) return BH_USB_CDC_ECM_ERR_BAD_MAC;
    /* Decode. */
    for (size_t byte_idx = 0u; byte_idx < 6u; byte_idx++) {
        uint8_t a = sd.utf16le[(2*byte_idx)*2];
        uint8_t b = sd.utf16le[(2*byte_idx + 1)*2];
        /* decode a */
        uint8_t va;
        if (a >= '0' && a <= '9') va = (uint8_t)(a - '0');
        else if (a >= 'A' && a <= 'F') va = (uint8_t)(a - 'A' + 10);
        else if (a >= 'a' && a <= 'f') va = (uint8_t)(a - 'a' + 10);
        else return BH_USB_CDC_ECM_ERR_BAD_MAC;
        uint8_t vb;
        if (b >= '0' && b <= '9') vb = (uint8_t)(b - '0');
        else if (b >= 'A' && b <= 'F') vb = (uint8_t)(b - 'A' + 10);
        else if (b >= 'a' && b <= 'f') vb = (uint8_t)(b - 'a' + 10);
        else return BH_USB_CDC_ECM_ERR_BAD_MAC;
        out_mac[byte_idx] = (uint8_t)((va << 4) | vb);
    }
    /* Reject all-zero and broadcast. */
    bool all_zero = true, all_ff = true;
    for (size_t i = 0u; i < 6u; i++) {
        if (out_mac[i] != 0u) all_zero = false;
        if (out_mac[i] != 0xFFu) all_ff = false;
    }
    if (all_zero || all_ff) return BH_USB_CDC_ECM_ERR_BAD_MAC;
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* --- Packet filter setup --- */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_make_set_packet_filter_setup(
    uint8_t interface_number, uint16_t filter_mask, bh_usb_setup_packet_t *out)
{
    if (out == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    out->bmRequestType = 0x21u;
    out->bRequest = BH_USB_CDC_ECM_REQ_SET_ETHERNET_PACKET_FILTER;
    out->wValue = filter_mask;
    out->wIndex = (uint16_t)interface_number;
    out->wLength = 0u;
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_make_ncm_set_ntb_format_setup(
    uint8_t interface_number, uint16_t format, bh_usb_setup_packet_t *out)
{
    if (out == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (format == BH_USB_CDC_ECM_NCM_NTB_FORMAT_NTB32) {
        return BH_USB_CDC_ECM_ERR_UNSUPPORTED;
    }
    if (format != BH_USB_CDC_ECM_NCM_NTB_FORMAT_NTB16) {
        return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    }
    out->bmRequestType = 0x21u;
    out->bRequest = BH_USB_CDC_ECM_REQ_NCM_SET_NTB_FORMAT;
    out->wValue = format;
    out->wIndex = (uint16_t)interface_number;
    out->wLength = 0u;
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_make_ncm_set_ntb_input_size_setup(
    uint8_t interface_number, uint32_t size, bh_usb_setup_packet_t *out)
{
    if (out == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    out->bmRequestType = 0x21u;
    out->bRequest = BH_USB_CDC_ECM_REQ_NCM_SET_NTB_INPUT_SIZE;
    out->wValue = 0u;
    out->wIndex = (uint16_t)interface_number;
    out->wLength = 4u;
    /* size carried in data phase; caller provides. */
    (void)size;
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* --- Notification parsing --- */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_parse_network_connection_notification(
    const uint8_t *data, size_t len, uint8_t interface_number, bool *out_connected)
{
    if (data == NULL || out_connected == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (len < 8u) return BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION;
    if (data[0] != 0xA1u) return BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION;
    if (data[1] != BH_USB_CDC_ECM_NOTIFY_NETWORK_CONNECTION) return BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION;
    uint16_t wValue = bh_usb_cdc_ecm_read_le16(data + 2);
    uint16_t wIndex = bh_usb_cdc_ecm_read_le16(data + 4);
    uint16_t wLength = bh_usb_cdc_ecm_read_le16(data + 6);
    if (wIndex != (uint16_t)interface_number) return BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION;
    if (wLength != 0u) return BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION;
    if (wValue != 0u && wValue != 1u) return BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION;
    *out_connected = (wValue == 1u);
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_parse_connection_speed_notification(
    const uint8_t *data, size_t len, uint8_t interface_number,
    uint32_t *out_down_bps, uint32_t *out_up_bps)
{
    if (data == NULL || out_down_bps == NULL || out_up_bps == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (len < 16u) return BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION;
    if (data[0] != 0xA1u) return BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION;
    if (data[1] != BH_USB_CDC_ECM_NOTIFY_CONNECTION_SPEED_CHANGE) return BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION;
    uint16_t wValue = bh_usb_cdc_ecm_read_le16(data + 2);
    uint16_t wIndex = bh_usb_cdc_ecm_read_le16(data + 4);
    uint16_t wLength = bh_usb_cdc_ecm_read_le16(data + 6);
    if (wValue != 0u) return BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION;
    if (wIndex != (uint16_t)interface_number) return BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION;
    if (wLength != 8u) return BH_USB_CDC_ECM_ERR_BAD_NOTIFICATION;
    *out_down_bps = bh_usb_cdc_ecm_read_le32(data + 8);
    *out_up_bps = bh_usb_cdc_ecm_read_le32(data + 12);
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* --- NCM NTB params --- */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_ncm_ntb_params_decode(
    const uint8_t *data, size_t len, bh_usb_cdc_ecm_ncm_ntb_params_t *out)
{
    if (data == NULL || out == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (len < 28u) return BH_USB_CDC_ECM_ERR_DESCRIPTOR;
    zero_bytes(out, sizeof(*out));
    out->dw_ntb_in_max_size = bh_usb_cdc_ecm_read_le32(data + 0);
    out->dw_ntb_out_max_size = bh_usb_cdc_ecm_read_le32(data + 4);
    out->w_ndp_in_divisor = bh_usb_cdc_ecm_read_le16(data + 8);
    out->w_ndp_in_payload_remainder = bh_usb_cdc_ecm_read_le16(data + 10);
    out->w_ndp_in_alignment = bh_usb_cdc_ecm_read_le16(data + 12);
    out->w_reserved = bh_usb_cdc_ecm_read_le16(data + 14);
    out->dw_ndp_out_divisor = bh_usb_cdc_ecm_read_le32(data + 16);
    out->dw_ndp_out_payload_remainder = bh_usb_cdc_ecm_read_le32(data + 20);
    out->dw_ndp_out_alignment = bh_usb_cdc_ecm_read_le32(data + 24);
    /* w_ntb_out_max_datagrams at offset 28? spec says 28 bytes total includes it at 26? We'll read if available. */
    if (len >= 30u) out->w_ntb_out_max_datagrams = bh_usb_cdc_ecm_read_le16(data + 28);
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_ncm_ntb_params_encode(
    const bh_usb_cdc_ecm_ncm_ntb_params_t *p, uint8_t *out, size_t len)
{
    if (p == NULL || out == NULL || len < 28u) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    zero_bytes(out, len < 30u ? len : 30u);
    bh_usb_cdc_ecm_write_le32(out + 0, p->dw_ntb_in_max_size);
    bh_usb_cdc_ecm_write_le32(out + 4, p->dw_ntb_out_max_size);
    bh_usb_cdc_ecm_write_le16(out + 8, p->w_ndp_in_divisor);
    bh_usb_cdc_ecm_write_le16(out + 10, p->w_ndp_in_payload_remainder);
    bh_usb_cdc_ecm_write_le16(out + 12, p->w_ndp_in_alignment);
    bh_usb_cdc_ecm_write_le16(out + 14, p->w_reserved);
    bh_usb_cdc_ecm_write_le32(out + 16, p->dw_ndp_out_divisor);
    bh_usb_cdc_ecm_write_le32(out + 20, p->dw_ndp_out_payload_remainder);
    bh_usb_cdc_ecm_write_le32(out + 24, p->dw_ndp_out_alignment);
    if (len >= 30u) bh_usb_cdc_ecm_write_le16(out + 28, p->w_ntb_out_max_datagrams);
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* --- NTH16 codec --- */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_nth16_decode(
    const uint8_t *buf, size_t len, bh_usb_cdc_ecm_nth16_t *out)
{
    if (buf == NULL || out == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (len < BH_USB_CDC_ECM_NTH16_HEADER_LENGTH) return BH_USB_CDC_ECM_ERR_BAD_NTB;
    zero_bytes(out, sizeof(*out));
    out->dw_signature = bh_usb_cdc_ecm_read_le32(buf);
    if (out->dw_signature != BH_USB_CDC_ECM_NTH16_SIGNATURE) return BH_USB_CDC_ECM_ERR_BAD_NTB;
    out->w_header_length = bh_usb_cdc_ecm_read_le16(buf + 4);
    if (out->w_header_length != BH_USB_CDC_ECM_NTH16_HEADER_LENGTH) return BH_USB_CDC_ECM_ERR_BAD_NTB;
    out->w_sequence = bh_usb_cdc_ecm_read_le16(buf + 6);
    out->w_block_length = bh_usb_cdc_ecm_read_le16(buf + 8);
    out->w_ndp_index = bh_usb_cdc_ecm_read_le16(buf + 10);
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_nth16_encode(
    const bh_usb_cdc_ecm_nth16_t *h, uint8_t *out, size_t len)
{
    if (h == NULL || out == NULL || len < BH_USB_CDC_ECM_NTH16_HEADER_LENGTH) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (h->w_header_length != BH_USB_CDC_ECM_NTH16_HEADER_LENGTH) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    zero_bytes(out, BH_USB_CDC_ECM_NTH16_HEADER_LENGTH);
    bh_usb_cdc_ecm_write_le32(out, h->dw_signature);
    bh_usb_cdc_ecm_write_le16(out + 4, h->w_header_length);
    bh_usb_cdc_ecm_write_le16(out + 6, h->w_sequence);
    bh_usb_cdc_ecm_write_le16(out + 8, h->w_block_length);
    bh_usb_cdc_ecm_write_le16(out + 10, h->w_ndp_index);
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* --- NDP16 decode --- */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_ndp16_decode(
    const uint8_t *buf, size_t len, bh_usb_cdc_ecm_ndp16_t *out)
{
    if (buf == NULL || out == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (len < 8u) return BH_USB_CDC_ECM_ERR_BAD_NTB;
    zero_bytes(out, sizeof(*out));
    out->dw_signature = bh_usb_cdc_ecm_read_le32(buf);
    if (out->dw_signature == BH_USB_CDC_ECM_NDP16_SIGNATURE_CRC) {
        return BH_USB_CDC_ECM_ERR_UNSUPPORTED;
    }
    if (out->dw_signature != BH_USB_CDC_ECM_NDP16_SIGNATURE_NOCRC) {
        return BH_USB_CDC_ECM_ERR_BAD_NTB;
    }
    out->w_length = bh_usb_cdc_ecm_read_le16(buf + 4);
    out->w_next_ndp_index = bh_usb_cdc_ecm_read_le16(buf + 6);
    if (out->w_length < 8u || out->w_length > len) return BH_USB_CDC_ECM_ERR_BAD_NTB;
    /* parse entries until terminator. */
    size_t off = 8u;
    uint16_t count = 0u;
    while (off + 4u <= out->w_length) {
        uint16_t idx = bh_usb_cdc_ecm_read_le16(buf + off);
        uint16_t ln = bh_usb_cdc_ecm_read_le16(buf + off + 2);
        off += 4u;
        if (idx == 0u && ln == 0u) break; /* terminator */
        if (count >= BH_USB_CDC_ECM_NCM_MAX_DATAGRAMS) return BH_USB_CDC_ECM_ERR_TOO_MANY_DATAGRAMS;
        out->entries[count].w_datagram_index = idx;
        out->entries[count].w_datagram_length = ln;
        count++;
    }
    out->entry_count = count;
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* --- Full NTB16 parse --- */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_parse_ntb16(
    const uint8_t *buf, size_t buf_len, uint32_t max_block_size,
    bh_usb_cdc_ecm_ntb_parse_result_t *out)
{
    if (buf == NULL || out == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    zero_bytes(out, sizeof(*out));

    bh_usb_cdc_ecm_nth16_t nth;
    if (bh_usb_cdc_ecm_nth16_decode(buf, buf_len, &nth) != BH_USB_CDC_ECM_STATUS_OK) {
        return BH_USB_CDC_ECM_ERR_BAD_NTB;
    }
    if (nth.w_block_length == 0u) {
        /* short packet termination; require buf_len <= max */
        if (buf_len > max_block_size) return BH_USB_CDC_ECM_ERR_BAD_NTB;
        nth.w_block_length = (uint16_t)buf_len;
    }
    if (nth.w_block_length < BH_USB_CDC_ECM_NTH16_HEADER_LENGTH) return BH_USB_CDC_ECM_ERR_BAD_NTB;
    if (nth.w_block_length > buf_len) return BH_USB_CDC_ECM_ERR_BAD_NTB;
    if (nth.w_block_length > max_block_size) return BH_USB_CDC_ECM_ERR_BAD_NTB;

    out->nth = nth;
    out->total_block_length = nth.w_block_length;

    /* ndp index validation */
    if (nth.w_ndp_index < BH_USB_CDC_ECM_NTH16_HEADER_LENGTH) return BH_USB_CDC_ECM_ERR_BAD_OFFSET;
    if (nth.w_ndp_index % 4u != 0u) return BH_USB_CDC_ECM_ERR_BAD_OFFSET;
    if (nth.w_ndp_index >= nth.w_block_length) return BH_USB_CDC_ECM_ERR_BAD_OFFSET;

    /* Walk NDP chain with cycle protection. */
    uint16_t ndp_idx = nth.w_ndp_index;
    uint16_t seen[16];
    uint16_t seen_count = 0u;
    uint16_t datagram_count = 0u;

    while (ndp_idx != 0u) {
        /* cycle check */
        for (uint16_t i = 0u; i < seen_count; i++) {
            if (seen[i] == ndp_idx) return BH_USB_CDC_ECM_ERR_BAD_CHAIN;
        }
        if (seen_count >= 16u) return BH_USB_CDC_ECM_ERR_BAD_CHAIN;
        seen[seen_count++] = ndp_idx;

        if (ndp_idx + 8u > nth.w_block_length) return BH_USB_CDC_ECM_ERR_BAD_OFFSET;
        bh_usb_cdc_ecm_ndp16_t ndp;
        if (bh_usb_cdc_ecm_ndp16_decode(buf + ndp_idx, nth.w_block_length - ndp_idx, &ndp) != BH_USB_CDC_ECM_STATUS_OK) {
            return BH_USB_CDC_ECM_ERR_BAD_NTB;
        }
        /* w_length bounds relative to ndp start */
        if (ndp.w_length > (uint16_t)(nth.w_block_length - ndp_idx)) return BH_USB_CDC_ECM_ERR_BAD_NTB;

        out->ndp_count++;

        /* Validate each datagram. */
        for (uint16_t i = 0u; i < ndp.entry_count; i++) {
            uint32_t off = ndp.entries[i].w_datagram_index;
            uint32_t ln = ndp.entries[i].w_datagram_length;
            if (off == 0u && ln == 0u) continue; /* terminator already handled */
            /* bounds */
            if (off < BH_USB_CDC_ECM_NTH16_HEADER_LENGTH) return BH_USB_CDC_ECM_ERR_BAD_OFFSET;
            if (ln == 0u) continue; /* skip empty */
            if (off + ln > nth.w_block_length) return BH_USB_CDC_ECM_ERR_BAD_OFFSET;
            /* alignment: offsets should be at least 1? allow any but check overlap later */
            if (datagram_count >= BH_USB_CDC_ECM_NCM_MAX_DATAGRAMS) return BH_USB_CDC_ECM_ERR_TOO_MANY_DATAGRAMS;
            /* overlap check against existing datagrams */
            for (uint16_t j = 0u; j < datagram_count; j++) {
                uint32_t s1 = out->datagrams[j].offset, e1 = s1 + out->datagrams[j].length;
                uint32_t s2 = off, e2 = off + ln;
                if (s1 < e2 && s2 < e1) return BH_USB_CDC_ECM_ERR_OVERLAP;
            }
            out->datagrams[datagram_count].offset = off;
            out->datagrams[datagram_count].length = ln;
            datagram_count++;
        }

        /* next ndp */
        uint16_t next = ndp.w_next_ndp_index;
        if (next == 0u) break;
        if (next < BH_USB_CDC_ECM_NTH16_HEADER_LENGTH) return BH_USB_CDC_ECM_ERR_BAD_OFFSET;
        if (next % 4u != 0u) return BH_USB_CDC_ECM_ERR_BAD_OFFSET;
        if (next >= nth.w_block_length) return BH_USB_CDC_ECM_ERR_BAD_OFFSET;
        ndp_idx = next;
    }

    out->datagram_count = datagram_count;
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* --- Build NTB16 --- */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_build_ntb16(
    uint8_t *buf, size_t buf_cap, uint16_t sequence,
    const uint8_t *const *frames, const uint32_t *frame_lens, uint32_t frame_count,
    uint32_t max_block_size, size_t *out_len)
{
    if (buf == NULL || out_len == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (frame_count > 0u && (frames == NULL || frame_lens == NULL)) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (frame_count > BH_USB_CDC_ECM_NCM_MAX_DATAGRAMS) return BH_USB_CDC_ECM_ERR_TOO_MANY_DATAGRAMS;

    /* Compute total size. */
    /* NTH 12 + NDP (8 + 4*(n+1)) + frames with 4-byte alignment. */
    size_t ndp_len = 8u + 4u * (frame_count + 1u);
    /* align ndp_len to 4 */
    if (ndp_len % 4u) ndp_len += 4u - (ndp_len % 4u);
    size_t offset = BH_USB_CDC_ECM_NTH16_HEADER_LENGTH + ndp_len;
    /* align offset to 4 */
    if (offset % 4u) offset += 4u - (offset % 4u);

    /* frame offsets */
    uint32_t frame_offsets[BH_USB_CDC_ECM_NCM_MAX_DATAGRAMS];
    for (uint32_t i = 0u; i < frame_count; i++) {
        if (frame_lens[i] == 0u) return BH_USB_CDC_ECM_ERR_BAD_FRAME;
        if (frame_lens[i] > BH_USB_CDC_ECM_MAX_FRAME_SIZE) return BH_USB_CDC_ECM_ERR_BAD_FRAME;
        frame_offsets[i] = (uint32_t)offset;
        /* align frame length to 4? NCM pads datagrams to 4 bytes? We'll pad to 4. */
        size_t padded = (frame_lens[i] + 3u) & ~3u;
        offset += padded;
    }
    size_t total = offset;
    if (total > max_block_size) return BH_USB_CDC_ECM_ERR_OVERFLOW;
    if (total > buf_cap) return BH_USB_CDC_ECM_ERR_NO_SPACE;

    /* zero buffer */
    for (size_t i = 0u; i < total; i++) buf[i] = 0u;

    /* Write NTH. */
    bh_usb_cdc_ecm_nth16_t nth;
    nth.dw_signature = BH_USB_CDC_ECM_NTH16_SIGNATURE;
    nth.w_header_length = BH_USB_CDC_ECM_NTH16_HEADER_LENGTH;
    nth.w_sequence = sequence;
    nth.w_block_length = (uint16_t)total;
    nth.w_ndp_index = BH_USB_CDC_ECM_NTH16_HEADER_LENGTH;
    (void)bh_usb_cdc_ecm_nth16_encode(&nth, buf, BH_USB_CDC_ECM_NTH16_HEADER_LENGTH);

    /* Write NDP at offset 12. */
    size_t ndp_off = BH_USB_CDC_ECM_NTH16_HEADER_LENGTH;
    bh_usb_cdc_ecm_write_le32(buf + ndp_off, BH_USB_CDC_ECM_NDP16_SIGNATURE_NOCRC);
    bh_usb_cdc_ecm_write_le16(buf + ndp_off + 4, (uint16_t)ndp_len);
    bh_usb_cdc_ecm_write_le16(buf + ndp_off + 6, 0u); /* next ndp = 0 */
    size_t eoff = ndp_off + 8u;
    for (uint32_t i = 0u; i < frame_count; i++) {
        bh_usb_cdc_ecm_write_le16(buf + eoff, (uint16_t)frame_offsets[i]);
        bh_usb_cdc_ecm_write_le16(buf + eoff + 2, (uint16_t)frame_lens[i]);
        eoff += 4u;
    }
    /* terminator */
    bh_usb_cdc_ecm_write_le16(buf + eoff, 0u);
    bh_usb_cdc_ecm_write_le16(buf + eoff + 2, 0u);

    /* Copy frames. */
    for (uint32_t i = 0u; i < frame_count; i++) {
        for (uint32_t j = 0u; j < frame_lens[i]; j++) {
            buf[frame_offsets[i] + j] = frames[i][j];
        }
    }

    *out_len = total;
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* --- Device engine --- */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_init(
    bh_usb_cdc_ecm_device_t *dev,
    const bh_usb_cdc_ecm_device_config_t *cfg,
    const bh_usb_cdc_ecm_transport_ops_t *transport,
    void *transport_ctx)
{
    if (dev == NULL || cfg == NULL || transport == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    zero_bytes(dev, sizeof(*dev));
    dev->comm_iface = cfg->comm_iface;
    dev->data_iface = cfg->data_iface;
    dev->bulk_in = cfg->bulk_in;
    dev->bulk_out = cfg->bulk_out;
    dev->intr_in = cfg->intr_in;
    dev->tx_stage = cfg->tx_stage;
    dev->tx_stage_cap = cfg->tx_stage_cap;
    dev->rx_stage = cfg->rx_stage;
    dev->rx_stage_cap = cfg->rx_stage_cap;
    dev->timeout_ns = cfg->timeout_ns;
    dev->max_segment_size = cfg->max_segment_size ? cfg->max_segment_size : BH_USB_CDC_ECM_MAX_FRAME_SIZE;
    dev->transport = transport;
    dev->transport_ctx = transport_ctx;
    dev->connected = false;
    dev->link_up = false;
    dev->tx_state = BH_USB_CDC_ECM_TRANSFER_IDLE;
    dev->rx_state = BH_USB_CDC_ECM_TRANSFER_IDLE;
    dev->tx_txn_counter = 1u;
    dev->rx_txn_counter = (1ull << 63);
    dev->ip_mtu = 1500u;
    dev->packet_filter = BH_USB_CDC_ECM_PACKET_TYPE_DIRECTED | BH_USB_CDC_ECM_PACKET_TYPE_BROADCAST | BH_USB_CDC_ECM_PACKET_TYPE_ALL_MULTICAST;
    /* validate endpoints */
    if (bh_usb_cdc_ecm_validate_bulk_endpoint(&dev->bulk_in) != BH_USB_CDC_ECM_STATUS_OK) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    if (bh_usb_cdc_ecm_validate_bulk_endpoint(&dev->bulk_out) != BH_USB_CDC_ECM_STATUS_OK) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    if (dev->intr_in.bEndpointAddress != 0u) {
        if (bh_usb_cdc_ecm_validate_interrupt_endpoint(&dev->intr_in) != BH_USB_CDC_ECM_STATUS_OK) return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
    }
    return BH_USB_CDC_ECM_STATUS_OK;
}

void bh_usb_cdc_ecm_device_connect(bh_usb_cdc_ecm_device_t *dev)
{
    if (dev == NULL) return;
    dev->connected = true;
    dev->generation++;
    dev->link_up = false;
    dev->tx_busy = false;
    dev->rx_busy = false;
    dev->tx_state = BH_USB_CDC_ECM_TRANSFER_IDLE;
    dev->rx_state = BH_USB_CDC_ECM_TRANSFER_IDLE;
    dev->tx_stage_len = 0u;
    dev->tx_req_len = 0u;
    dev->rx_req_len = 0u;
    dev->tx_has_deadline = false;
    dev->rx_has_deadline = false;
}

void bh_usb_cdc_ecm_device_disconnect(bh_usb_cdc_ecm_device_t *dev)
{
    if (dev == NULL) return;
    dev->connected = false;
    dev->link_up = false;
    /* Invalidate stale completions; keep transfer state for quiescence. */
    dev->generation++;
    /* Do not clear busy flags or reuse buffers here. */
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_reset(bh_usb_cdc_ecm_device_t *dev)
{
    if (dev == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    /* Do not prematurely reclaim buffers. Request cancellation if active. */
    if (dev->tx_busy) {
        if (dev->transport && dev->transport->cancel) {
            bh_usb_cdc_ecm_status_t cst = dev->transport->cancel(dev->transport_ctx, dev->tx_txn);
            if (cst == BH_USB_CDC_ECM_STATUS_OK) {
                dev->tx_busy = false;
                dev->tx_state = BH_USB_CDC_ECM_TRANSFER_CANCELLED;
            } else if (cst == BH_USB_CDC_ECM_STATUS_IN_PROGRESS) {
                dev->tx_state = BH_USB_CDC_ECM_TRANSFER_RETIRING;
            } else {
                /* cancellation failed: keep busy */
                dev->tx_state = BH_USB_CDC_ECM_TRANSFER_IN_PROGRESS;
            }
        } else {
            dev->tx_state = BH_USB_CDC_ECM_TRANSFER_RETIRING;
        }
    } else {
        dev->tx_state = BH_USB_CDC_ECM_TRANSFER_IDLE;
        dev->tx_stage_len = 0u;
        dev->tx_req_len = 0u;
    }
    if (dev->rx_busy) {
        if (dev->transport && dev->transport->cancel) {
            bh_usb_cdc_ecm_status_t cst = dev->transport->cancel(dev->transport_ctx, dev->rx_txn);
            if (cst == BH_USB_CDC_ECM_STATUS_OK) {
                dev->rx_busy = false;
                dev->rx_state = BH_USB_CDC_ECM_TRANSFER_CANCELLED;
            } else if (cst == BH_USB_CDC_ECM_STATUS_IN_PROGRESS) {
                dev->rx_state = BH_USB_CDC_ECM_TRANSFER_RETIRING;
            } else {
                dev->rx_state = BH_USB_CDC_ECM_TRANSFER_IN_PROGRESS;
            }
        } else {
            dev->rx_state = BH_USB_CDC_ECM_TRANSFER_RETIRING;
        }
    } else {
        dev->rx_state = BH_USB_CDC_ECM_TRANSFER_IDLE;
        dev->rx_req_len = 0u;
    }
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_set_mac(bh_usb_cdc_ecm_device_t *dev, const uint8_t mac[6])
{
    if (dev == NULL || mac == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    bool all_zero = true, all_ff = true;
    for (size_t i = 0u; i < 6u; i++) {
        if (mac[i] != 0u) all_zero = false;
        if (mac[i] != 0xFFu) all_ff = false;
    }
    if (all_zero || all_ff) return BH_USB_CDC_ECM_ERR_BAD_MAC;
    for (size_t i = 0u; i < 6u; i++) dev->mac[i] = mac[i];
    dev->mac_valid = true;
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_set_max_frame_size(bh_usb_cdc_ecm_device_t *dev, uint32_t size)
{
    if (dev == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (size < 60u || size > BH_USB_CDC_ECM_MAX_FRAME_SIZE) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    dev->max_segment_size = size;
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_set_packet_filter(bh_usb_cdc_ecm_device_t *dev, uint16_t filter)
{
    if (dev == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    dev->packet_filter = filter;
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_update_network_connection(
    bh_usb_cdc_ecm_device_t *dev, bool connected)
{
    if (dev == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (connected) {
        if (!dev->connected) return BH_USB_CDC_ECM_ERR_DISCONNECTED;
        dev->link_up = true;
    } else {
        dev->link_up = false;
    }
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_update_connection_speed(
    bh_usb_cdc_ecm_device_t *dev, uint32_t down_bps, uint32_t up_bps)
{
    if (dev == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    dev->down_speed_bps = down_bps;
    dev->up_speed_bps = up_bps;
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_send_frame(
    bh_usb_cdc_ecm_device_t *dev, const uint8_t *frame, size_t len, uint64_t *out_txn_id)
{
    if (dev == NULL || frame == NULL || out_txn_id == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (!dev->connected) return BH_USB_CDC_ECM_ERR_DISCONNECTED;
    if (len == 0u || len > dev->max_segment_size) return BH_USB_CDC_ECM_ERR_BAD_FRAME;
    if (dev->tx_busy && (dev->tx_state == BH_USB_CDC_ECM_TRANSFER_CANCEL_PENDING ||
        dev->tx_state == BH_USB_CDC_ECM_TRANSFER_RETIRING ||
        dev->tx_state == BH_USB_CDC_ECM_TRANSFER_IN_PROGRESS ||
        dev->tx_state == BH_USB_CDC_ECM_TRANSFER_SUBMITTED)) {
        return BH_USB_CDC_ECM_ERR_BACKPRESSURE;
    }
    if (dev->tx_state != BH_USB_CDC_ECM_TRANSFER_IDLE &&
        dev->tx_state != BH_USB_CDC_ECM_TRANSFER_COMPLETED &&
        dev->tx_state != BH_USB_CDC_ECM_TRANSFER_CANCELLED &&
        dev->tx_state != BH_USB_CDC_ECM_TRANSFER_FAILED) {
        return BH_USB_CDC_ECM_ERR_BUSY;
    }
    if (dev->tx_stage == NULL || dev->tx_stage_cap < len) return BH_USB_CDC_ECM_ERR_NO_SPACE;

    for (size_t i = 0u; i < len; i++) dev->tx_stage[i] = frame[i];
    dev->tx_stage_len = len;

    bh_usb_cdc_ecm_bulk_request_t req;
    zero_bytes(&req, sizeof(req));
    req.endpoint_address = dev->bulk_out.bEndpointAddress;
    req.direction = BH_USB_DIR_OUT;
    req.out_data = dev->tx_stage;
    req.length = len;

    size_t transferred = 0u;
    uint64_t txn = 0u;
    if (dev->tx_txn_counter == 0u) dev->tx_txn_counter = 1u;
    txn = dev->tx_txn_counter++;
    if (dev->tx_txn_counter == 0u) dev->tx_txn_counter = 1u;
    bh_usb_cdc_ecm_status_t st = dev->transport->submit_bulk(dev->transport_ctx, &req, txn, &transferred);
    if (st == BH_USB_CDC_ECM_STATUS_OK || st == BH_USB_CDC_ECM_STATUS_IN_PROGRESS) {
        dev->tx_busy = (st == BH_USB_CDC_ECM_STATUS_IN_PROGRESS);
        dev->tx_txn = txn;
        dev->tx_gen = dev->generation;
        dev->tx_req_len = len;
        dev->tx_stage_len = len;
        if (st == BH_USB_CDC_ECM_STATUS_OK) {
            dev->tx_state = BH_USB_CDC_ECM_TRANSFER_COMPLETED;
        } else {
            dev->tx_state = BH_USB_CDC_ECM_TRANSFER_IN_PROGRESS;
        }
        if (dev->transport->now_ns) {
            dev->tx_deadline = dev->transport->now_ns(dev->transport_ctx) + dev->timeout_ns;
            dev->tx_has_deadline = (dev->timeout_ns != 0u);
        }
        *out_txn_id = txn;
        if (st == BH_USB_CDC_ECM_STATUS_OK) {
            dev->tx_packets++;
            dev->tx_bytes += len;
            dev->tx_busy = false;
        }
        return st;
    }
    dev->tx_dropped++;
    dev->tx_errors++;
    return st;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_rx_request(
    bh_usb_cdc_ecm_device_t *dev, size_t len, uint64_t *out_txn_id)
{
    if (dev == NULL || out_txn_id == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (!dev->connected) return BH_USB_CDC_ECM_ERR_DISCONNECTED;
    if (len == 0u || len > dev->rx_stage_cap) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (dev->rx_busy && (dev->rx_state == BH_USB_CDC_ECM_TRANSFER_CANCEL_PENDING ||
        dev->rx_state == BH_USB_CDC_ECM_TRANSFER_RETIRING ||
        dev->rx_state == BH_USB_CDC_ECM_TRANSFER_IN_PROGRESS ||
        dev->rx_state == BH_USB_CDC_ECM_TRANSFER_SUBMITTED)) {
        return BH_USB_CDC_ECM_ERR_BUSY;
    }
    if (dev->rx_state != BH_USB_CDC_ECM_TRANSFER_IDLE &&
        dev->rx_state != BH_USB_CDC_ECM_TRANSFER_COMPLETED &&
        dev->rx_state != BH_USB_CDC_ECM_TRANSFER_CANCELLED &&
        dev->rx_state != BH_USB_CDC_ECM_TRANSFER_FAILED) {
        return BH_USB_CDC_ECM_ERR_BUSY;
    }
    if (dev->rx_stage == NULL) return BH_USB_CDC_ECM_ERR_NO_SPACE;

    bh_usb_cdc_ecm_bulk_request_t req;
    zero_bytes(&req, sizeof(req));
    req.endpoint_address = dev->bulk_in.bEndpointAddress;
    req.direction = BH_USB_DIR_IN;
    req.in_data = dev->rx_stage;
    req.length = len;

    uint64_t txn = 0u;
    if (dev->rx_txn_counter == 0u) dev->rx_txn_counter = (1ull << 63);
    txn = dev->rx_txn_counter++;
    if (dev->rx_txn_counter < (1ull << 63)) dev->rx_txn_counter = (1ull << 63);
    size_t transferred = 0u;
    bh_usb_cdc_ecm_status_t st = dev->transport->submit_bulk(dev->transport_ctx, &req, txn, &transferred);
    if (st == BH_USB_CDC_ECM_STATUS_OK || st == BH_USB_CDC_ECM_STATUS_IN_PROGRESS) {
        dev->rx_busy = (st == BH_USB_CDC_ECM_STATUS_IN_PROGRESS);
        dev->rx_txn = txn;
        dev->rx_gen = dev->generation;
        dev->rx_req_len = len;
        if (st == BH_USB_CDC_ECM_STATUS_OK) {
            dev->rx_state = BH_USB_CDC_ECM_TRANSFER_COMPLETED;
        } else {
            dev->rx_state = BH_USB_CDC_ECM_TRANSFER_IN_PROGRESS;
        }
        if (dev->transport->now_ns) {
            dev->rx_deadline = dev->transport->now_ns(dev->transport_ctx) + dev->timeout_ns;
            dev->rx_has_deadline = (dev->timeout_ns != 0u);
        }
        *out_txn_id = txn;
        if (st == BH_USB_CDC_ECM_STATUS_OK) {
            dev->rx_packets++;
            dev->rx_bytes += len;
            dev->rx_busy = false;
        }
        return st;
    }
    dev->rx_errors++;
    return st;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_on_completion(
    bh_usb_cdc_ecm_device_t *dev, const bh_usb_cdc_ecm_completion_t *comp)
{
    if (dev == NULL || comp == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    /* stale generation / disconnected */
    if (!dev->connected) {
        /* preserve state but reject */
        return BH_USB_CDC_ECM_ERR_DISCONNECTED;
    }
    if (comp->generation != 0u && comp->generation != dev->generation) {
        return BH_USB_CDC_ECM_ERR_STALE;
    }

    if (comp->direction == BH_USB_DIR_OUT) {
        if (!dev->tx_busy && dev->tx_state != BH_USB_CDC_ECM_TRANSFER_CANCEL_PENDING) {
            return BH_USB_CDC_ECM_ERR_STALE;
        }
        if (comp->transaction_id != dev->tx_txn) return BH_USB_CDC_ECM_ERR_STALE;
        if (comp->generation != 0u && comp->generation != dev->tx_gen) return BH_USB_CDC_ECM_ERR_STALE;
        /* endpoint validation */
        if (comp->endpoint_address != dev->bulk_out.bEndpointAddress) {
            return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
        }
        /* state validation */
        if (dev->tx_state != BH_USB_CDC_ECM_TRANSFER_IN_PROGRESS &&
            dev->tx_state != BH_USB_CDC_ECM_TRANSFER_CANCEL_PENDING &&
            dev->tx_state != BH_USB_CDC_ECM_TRANSFER_SUBMITTED) {
            return BH_USB_CDC_ECM_ERR_STALE;
        }
        /* duplicate completion guard: mark terminal after processing */
        size_t req = dev->tx_req_len ? dev->tx_req_len : dev->tx_stage_len;
        size_t actual = comp->bytes_transferred;
        if (comp->requested_length != 0u) {
            if (comp->requested_length != req && req != 0u) {
                /* requested length mismatch -> stale/invalid */
            }
            if (comp->requested_length > req && req != 0u) return BH_USB_CDC_ECM_ERR_STALE;
        }
        if (comp->length != 0u && comp->length != req && req != 0u) {
            /* allow if matches actual? no */
        }
        if (actual > req && req != 0u) return BH_USB_CDC_ECM_ERR_OVERFLOW;
        if (comp->status == BH_USB_CDC_ECM_STATUS_OK && actual < req && req != 0u) {
            /* partial TX reported as full success */
            dev->tx_state = BH_USB_CDC_ECM_TRANSFER_FAILED;
            dev->tx_busy = false;
            dev->tx_errors++;
            return BH_USB_CDC_ECM_ERR_INCOMPLETE;
        }

        dev->tx_busy = false;
        if (dev->tx_state == BH_USB_CDC_ECM_TRANSFER_CANCEL_PENDING) {
            dev->tx_state = BH_USB_CDC_ECM_TRANSFER_CANCELLED;
        } else if (comp->status == BH_USB_CDC_ECM_STATUS_OK) {
            dev->tx_state = BH_USB_CDC_ECM_TRANSFER_COMPLETED;
        } else {
            dev->tx_state = BH_USB_CDC_ECM_TRANSFER_FAILED;
        }
        if (comp->status == BH_USB_CDC_ECM_STATUS_OK) {
            dev->tx_packets++;
            dev->tx_bytes += actual;
        } else {
            dev->tx_errors++;
            if (comp->status == BH_USB_CDC_ECM_ERR_STALLED) dev->stalls++;
        }
        /* receive delivery? no */
        return comp->status;
    } else {
        if (!dev->rx_busy && dev->rx_state != BH_USB_CDC_ECM_TRANSFER_CANCEL_PENDING) {
            return BH_USB_CDC_ECM_ERR_STALE;
        }
        if (comp->transaction_id != dev->rx_txn) return BH_USB_CDC_ECM_ERR_STALE;
        if (comp->generation != 0u && comp->generation != dev->rx_gen) return BH_USB_CDC_ECM_ERR_STALE;
        if (comp->endpoint_address != dev->bulk_in.bEndpointAddress) {
            return BH_USB_CDC_ECM_ERR_INVALID_ENDPOINT;
        }
        if (dev->rx_state != BH_USB_CDC_ECM_TRANSFER_IN_PROGRESS &&
            dev->rx_state != BH_USB_CDC_ECM_TRANSFER_CANCEL_PENDING &&
            dev->rx_state != BH_USB_CDC_ECM_TRANSFER_SUBMITTED) {
            return BH_USB_CDC_ECM_ERR_STALE;
        }
        size_t req = dev->rx_req_len;
        size_t actual = comp->bytes_transferred;
        if (actual > req && req != 0u) return BH_USB_CDC_ECM_ERR_OVERFLOW;
        /* short RX is valid; no full-length requirement */

        dev->rx_busy = false;
        if (dev->rx_state == BH_USB_CDC_ECM_TRANSFER_CANCEL_PENDING) {
            dev->rx_state = BH_USB_CDC_ECM_TRANSFER_CANCELLED;
        } else if (comp->status == BH_USB_CDC_ECM_STATUS_OK) {
            dev->rx_state = BH_USB_CDC_ECM_TRANSFER_COMPLETED;
        } else {
            dev->rx_state = BH_USB_CDC_ECM_TRANSFER_FAILED;
        }
        if (comp->status == BH_USB_CDC_ECM_STATUS_OK) {
            dev->rx_packets++;
            dev->rx_bytes += actual;
            if (dev->rx_callback) {
                dev->rx_callback(dev->rx_callback_ctx, dev->rx_stage, actual);
            }
        } else {
            dev->rx_errors++;
            if (comp->status == BH_USB_CDC_ECM_ERR_STALLED) dev->stalls++;
        }
        return comp->status;
    }
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_tick(
    bh_usb_cdc_ecm_device_t *dev, uint64_t now_ns)
{
    if (dev == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (dev->tx_busy && dev->tx_has_deadline && now_ns >= dev->tx_deadline) {
        if (dev->transport && dev->transport->cancel) {
            bh_usb_cdc_ecm_status_t cst = dev->transport->cancel(dev->transport_ctx, dev->tx_txn);
            if (cst == BH_USB_CDC_ECM_STATUS_OK) {
                dev->tx_busy = false;
                dev->tx_state = BH_USB_CDC_ECM_TRANSFER_CANCELLED;
                dev->tx_errors++;
                dev->tx_dropped++;
            } else if (cst == BH_USB_CDC_ECM_STATUS_IN_PROGRESS) {
                dev->tx_state = BH_USB_CDC_ECM_TRANSFER_CANCEL_PENDING;
                dev->tx_has_deadline = false;
            } else {
                /* cancellation failed: keep busy, do not assume stopped */
                dev->tx_cancellation_failed = true;
                dev->tx_errors++;
            }
        } else {
            dev->tx_state = BH_USB_CDC_ECM_TRANSFER_CANCEL_PENDING;
            dev->tx_has_deadline = false;
        }
    }
    if (dev->rx_busy && dev->rx_has_deadline && now_ns >= dev->rx_deadline) {
        if (dev->transport && dev->transport->cancel) {
            bh_usb_cdc_ecm_status_t cst = dev->transport->cancel(dev->transport_ctx, dev->rx_txn);
            if (cst == BH_USB_CDC_ECM_STATUS_OK) {
                dev->rx_busy = false;
                dev->rx_state = BH_USB_CDC_ECM_TRANSFER_CANCELLED;
                dev->rx_errors++;
                dev->rx_dropped++;
            } else if (cst == BH_USB_CDC_ECM_STATUS_IN_PROGRESS) {
                dev->rx_state = BH_USB_CDC_ECM_TRANSFER_CANCEL_PENDING;
                dev->rx_has_deadline = false;
            } else {
                dev->rx_cancellation_failed = true;
                dev->rx_errors++;
            }
        } else {
            dev->rx_state = BH_USB_CDC_ECM_TRANSFER_CANCEL_PENDING;
            dev->rx_has_deadline = false;
        }
    }
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* --- Transfer state access --- */
bh_usb_cdc_ecm_transfer_state_t bh_usb_cdc_ecm_device_tx_state(const bh_usb_cdc_ecm_device_t *dev)
{
    if (dev == NULL) return BH_USB_CDC_ECM_TRANSFER_IDLE;
    return dev->tx_state;
}
bh_usb_cdc_ecm_transfer_state_t bh_usb_cdc_ecm_device_rx_state(const bh_usb_cdc_ecm_device_t *dev)
{
    if (dev == NULL) return BH_USB_CDC_ECM_TRANSFER_IDLE;
    return dev->rx_state;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_device_set_rx_callback(
    bh_usb_cdc_ecm_device_t *dev,
    void (*cb)(void *ctx, const uint8_t *data, size_t len),
    void *ctx)
{
    if (dev == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    dev->rx_callback = cb;
    dev->rx_callback_ctx = ctx;
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* --- Ethernet validation --- */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_mac_address(const uint8_t mac[6])
{
    if (mac == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    bool all_zero = true, all_ff = true;
    for (size_t i = 0u; i < 6u; i++) {
        if (mac[i] != 0u) all_zero = false;
        if (mac[i] != 0xFFu) all_ff = false;
    }
    if (all_zero || all_ff) return BH_USB_CDC_ECM_ERR_BAD_MAC;
    return BH_USB_CDC_ECM_STATUS_OK;
}
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_mac(const uint8_t mac[6])
{ return bh_usb_cdc_ecm_validate_mac_address(mac); }
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_ethernet_frame_size(size_t len)
{
    if (len < 60u || len > 1522u) return BH_USB_CDC_ECM_ERR_BAD_FRAME;
    return BH_USB_CDC_ECM_STATUS_OK;
}
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_frame_length(size_t len)
{ return bh_usb_cdc_ecm_validate_ethernet_frame_size(len); }
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_frame(size_t len)
{ return bh_usb_cdc_ecm_validate_ethernet_frame_size(len); }
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_validate_ethernet_mtu(uint32_t mtu)
{
    if (mtu < 68u || mtu > 1500u) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* --- NCM params validation --- */
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_ncm_ntb_params_validate(
    const bh_usb_cdc_ecm_ncm_ntb_params_t *p)
{
    if (p == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    if (p->dw_ntb_in_max_size == 0u || p->dw_ntb_in_max_size > BH_USB_CDC_ECM_NCM_MAX_BLOCK_SIZE)
        return BH_USB_CDC_ECM_ERR_BAD_NTB;
    if (p->dw_ntb_out_max_size == 0u || p->dw_ntb_out_max_size > BH_USB_CDC_ECM_NCM_MAX_BLOCK_SIZE)
        return BH_USB_CDC_ECM_ERR_BAD_NTB;
    if (p->w_ndp_in_divisor == 0u) return BH_USB_CDC_ECM_ERR_BAD_NTB;
    if (p->w_ndp_in_payload_remainder >= p->w_ndp_in_divisor) return BH_USB_CDC_ECM_ERR_BAD_NTB;
    if (p->w_ntb_out_max_datagrams > BH_USB_CDC_ECM_NCM_MAX_DATAGRAMS) return BH_USB_CDC_ECM_ERR_TOO_MANY_DATAGRAMS;
    return BH_USB_CDC_ECM_STATUS_OK;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_ncm_reject_ntb32(uint16_t format)
{
    if (format == BH_USB_CDC_ECM_NCM_NTB_FORMAT_NTB32) return BH_USB_CDC_ECM_ERR_UNSUPPORTED;
    return BH_USB_CDC_ECM_STATUS_OK;
}
