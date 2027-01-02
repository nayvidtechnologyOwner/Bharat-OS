// SPDX-License-Identifier: MIT
#ifndef BHARAT_DRIVER_USB_AUDIO_VIRTUAL_H
#define BHARAT_DRIVER_USB_AUDIO_VIRTUAL_H

#include "usb_audio.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t *pcm_storage;      /* received PCM bytes storage (caller-owned) */
    size_t pcm_capacity_bytes;  /* capacity in bytes */
    size_t *packet_size_storage; /* caller-owned array of submitted packet sizes */
    size_t packet_size_capacity;  /* number of entries */
    uint8_t *transfer_buf;     /* optional */
    size_t transfer_buf_cap;

    uint32_t sample_rate;
    uint8_t channels;

    uint64_t async_delay_ns;
    bool async_cancel_in_progress;
} bh_usb_audio_virtual_config_t;

typedef struct {
    uint8_t *pcm_storage;
    size_t pcm_capacity_bytes;
    size_t pcm_write_pos;
    size_t pcm_count;

    size_t *packet_sizes;
    size_t packet_size_capacity;
    size_t packet_size_count;
    size_t packet_size_head;

    uint32_t sample_rate;
    uint8_t channels;

    bool connected;
    uint32_t generation;

    bool inject_stall_next;
    bool inject_disconnect_next;
    bool inject_short_transfer;
    size_t short_transfer_bytes;
    bh_usb_audio_status_t inject_status_next;

    uint64_t async_delay_ns;
    bool async_cancel_in_progress;

#define BH_USB_AUDIO_VIRTUAL_MAX_PENDING 8u
    bool pending_valid[BH_USB_AUDIO_VIRTUAL_MAX_PENDING];
    bool pending_cancelled[BH_USB_AUDIO_VIRTUAL_MAX_PENDING];
    uint64_t pending_ready_ns[BH_USB_AUDIO_VIRTUAL_MAX_PENDING];
    bh_usb_audio_completion_t pending_comp[BH_USB_AUDIO_VIRTUAL_MAX_PENDING];
    size_t pending_head;
    size_t pending_tail;
    size_t pending_count;

    uint64_t now_ns;

    /* counters */
    uint64_t total_frames_submitted; /* by host? device tracks received */
    uint64_t total_frames_received;
    uint64_t total_packets_received;
    uint64_t dropped_frames;
    uint64_t transfer_errors;
    uint64_t stream_position_frames;
    uint64_t buffer_occupancy_frames;

    uint64_t commands;
    uint64_t resets;
    uint64_t disconnects;
    uint64_t stalls;
} bh_usb_audio_virtual_t;

bh_usb_audio_status_t bh_usb_audio_virtual_init(bh_usb_audio_virtual_t *vdev,
    const bh_usb_audio_virtual_config_t *config);

void bh_usb_audio_virtual_disconnect(bh_usb_audio_virtual_t *vdev);
bh_usb_audio_status_t bh_usb_audio_virtual_reconnect(bh_usb_audio_virtual_t *vdev);
bh_usb_audio_status_t bh_usb_audio_virtual_reset(bh_usb_audio_virtual_t *vdev);

void bh_usb_audio_virtual_advance_ns(bh_usb_audio_virtual_t *vdev, uint64_t delta_ns);

const bh_usb_audio_transport_ops_t *bh_usb_audio_virtual_transport_ops(void);

bh_usb_audio_status_t bh_usb_audio_virtual_step(bh_usb_audio_virtual_t *vdev);

bool bh_usb_audio_virtual_take_completion(bh_usb_audio_virtual_t *vdev, uint64_t now_ns,
    bh_usb_audio_completion_t *out);

bh_usb_audio_status_t bh_usb_audio_virtual_inject_completion(bh_usb_audio_virtual_t *vdev,
    const bh_usb_audio_completion_t *comp);

/* Accessors for observability */
size_t bh_usb_audio_virtual_packet_size_at(const bh_usb_audio_virtual_t *vdev, size_t index);
size_t bh_usb_audio_virtual_packet_size_count(const bh_usb_audio_virtual_t *vdev);

#ifdef __cplusplus
}
#endif

#endif /* BHARAT_DRIVER_USB_AUDIO_VIRTUAL_H */
