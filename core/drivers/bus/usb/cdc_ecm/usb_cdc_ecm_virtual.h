// SPDX-License-Identifier: MIT
#ifndef BHARAT_DRIVER_USB_CDC_ECM_VIRTUAL_H
#define BHARAT_DRIVER_USB_CDC_ECM_VIRTUAL_H

#include "usb_cdc_ecm.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t *io_buf;
    size_t io_cap;
    uint64_t async_delay_ns;
    bool async_cancel_in_progress;
    uint32_t max_frame_size;
} bh_usb_cdc_ecm_virtual_config_t;

typedef struct {
    uint8_t *io_buf;
    size_t io_cap;
    size_t io_head;
    size_t io_tail;
    size_t io_count;

    bool connected;
    uint32_t generation;

    bool inject_stall_next;
    bool inject_disconnect_next;
    bool inject_reset_next;
    bh_usb_cdc_ecm_status_t inject_transport_status_next;
    bool inject_short_transfer;
    size_t short_transfer_bytes;

    uint64_t async_delay_ns;
    bool async_cancel_in_progress;

    bool pending_valid;
    bool pending_cancelled;
    uint64_t pending_ready_ns;
    bh_usb_cdc_ecm_completion_t pending_comp;

    uint64_t now_ns;
    uint64_t commands;
    uint64_t resets;
    uint64_t disconnects;
    uint64_t stalls;
} bh_usb_cdc_ecm_virtual_t;

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_virtual_init(
    bh_usb_cdc_ecm_virtual_t *vdev,
    const bh_usb_cdc_ecm_virtual_config_t *config);

void bh_usb_cdc_ecm_virtual_disconnect(bh_usb_cdc_ecm_virtual_t *vdev);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_virtual_reconnect(bh_usb_cdc_ecm_virtual_t *vdev);
bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_virtual_reset(bh_usb_cdc_ecm_virtual_t *vdev);

void bh_usb_cdc_ecm_virtual_advance_ns(bh_usb_cdc_ecm_virtual_t *vdev, uint64_t delta_ns);

const bh_usb_cdc_ecm_transport_ops_t *bh_usb_cdc_ecm_virtual_transport_ops(void);

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_virtual_step(
    bh_usb_cdc_ecm_virtual_t *vdev, bh_usb_cdc_ecm_device_t *dev);

bool bh_usb_cdc_ecm_virtual_take_completion(
    bh_usb_cdc_ecm_virtual_t *vdev, uint64_t now_ns,
    bh_usb_cdc_ecm_completion_t *out);

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_virtual_inject_completion(
    bh_usb_cdc_ecm_virtual_t *vdev, bh_usb_cdc_ecm_device_t *dev,
    const bh_usb_cdc_ecm_completion_t *comp);

#ifdef __cplusplus
}
#endif

#endif /* BHARAT_DRIVER_USB_CDC_ECM_VIRTUAL_H */
