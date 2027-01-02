// SPDX-License-Identifier: MIT
#ifndef BHARAT_DRIVER_USB_AUDIO_H
#define BHARAT_DRIVER_USB_AUDIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "usb_descriptor.h"
#include "bharat/stacks/media/audio/bh_audio_common.h"
#include "bharat/stacks/media/audio/bh_pcm.h"
#include "bharat/stacks/media/audio/bh_audio_sink.h"
#include "usb_transport.h"

#ifdef __cplusplus
extern "C" {
#endif

/* USB Audio Class constants. */
#define BH_USB_AUDIO_CLASS 0x01u
#define BH_USB_AUDIO_SUBCLASS_AC 0x01u
#define BH_USB_AUDIO_SUBCLASS_AS 0x02u

/* Class-specific descriptor types. */
#define BH_USB_AUDIO_CS_INTERFACE 0x24u
#define BH_USB_AUDIO_CS_ENDPOINT 0x25u

/* AC functional descriptor subtypes. */
#define BH_USB_AUDIO_AC_HEADER 0x01u
#define BH_USB_AUDIO_AC_INPUT_TERMINAL 0x02u
#define BH_USB_AUDIO_AC_OUTPUT_TERMINAL 0x03u
#define BH_USB_AUDIO_AC_MIXER_UNIT 0x04u
#define BH_USB_AUDIO_AC_SELECTOR_UNIT 0x05u
#define BH_USB_AUDIO_AC_FEATURE_UNIT 0x06u
#define BH_USB_AUDIO_AC_PROCESSING_UNIT 0x07u
#define BH_USB_AUDIO_AC_EXTENSION_UNIT 0x08u

/* AS functional descriptor subtypes. */
#define BH_USB_AUDIO_AS_GENERAL 0x01u
#define BH_USB_AUDIO_AS_FORMAT_TYPE 0x02u

/* Format types. */
#define BH_USB_AUDIO_FORMAT_TYPE_I 0x01u

/* Terminal types (subset). */
#define BH_USB_AUDIO_TERM_USB_STREAMING 0x0101u
#define BH_USB_AUDIO_TERM_SPEAKER 0x0301u
#define BH_USB_AUDIO_TERM_HEADPHONES 0x0302u
#define BH_USB_AUDIO_TERM_MICROPHONE 0x0201u

/* Feature unit controls (bitmask). */
#define BH_USB_AUDIO_FU_MUTE 0x0001u
#define BH_USB_AUDIO_FU_VOLUME 0x0002u

/* Endpoint sync types (from bmAttributes bits 2..3). */
#define BH_USB_AUDIO_SYNC_NONE 0u
#define BH_USB_AUDIO_SYNC_ASYNC 1u
#define BH_USB_AUDIO_SYNC_ADAPTIVE 2u
#define BH_USB_AUDIO_SYNC_SYNC 3u

/* Supported initial formats. */
#define BH_USB_AUDIO_SUPPORTED_BITS 16u
#define BH_USB_AUDIO_SUPPORTED_CHANNELS_MONO 1u
#define BH_USB_AUDIO_SUPPORTED_CHANNELS_STEREO 2u

/* Resource limits. */
#ifndef BH_USB_AUDIO_MAX_TERMINALS
#define BH_USB_AUDIO_MAX_TERMINALS 8u
#endif
#ifndef BH_USB_AUDIO_MAX_FEATURE_UNITS
#define BH_USB_AUDIO_MAX_FEATURE_UNITS 4u
#endif
#ifndef BH_USB_AUDIO_MAX_ALT_SETTINGS
#define BH_USB_AUDIO_MAX_ALT_SETTINGS 8u
#endif
#ifndef BH_USB_AUDIO_MAX_SAMPLE_RATES
#define BH_USB_AUDIO_MAX_SAMPLE_RATES 8u
#endif
#ifndef BH_USB_AUDIO_MAX_OUTSTANDING_TRANSFERS
#define BH_USB_AUDIO_MAX_OUTSTANDING_TRANSFERS 8u
#endif
#ifndef BH_USB_AUDIO_MAX_PACKET_BYTES
#define BH_USB_AUDIO_MAX_PACKET_BYTES 1024u
#endif
#ifndef BH_USB_AUDIO_MAX_PACKET_SIZE_ENTRIES
#define BH_USB_AUDIO_MAX_PACKET_SIZE_ENTRIES 64u
#endif
#ifndef BH_USB_AUDIO_MAX_DEVICES
#define BH_USB_AUDIO_MAX_DEVICES 4u
#endif

/* Status codes. */
typedef enum {
    BH_USB_AUDIO_STATUS_OK = 0,
    BH_USB_AUDIO_STATUS_IN_PROGRESS = 1,

    BH_USB_AUDIO_ERR_INVALID_ARG = -1,
    BH_USB_AUDIO_ERR_DESCRIPTOR = -2,
    BH_USB_AUDIO_ERR_NO_INTERFACE = -3,
    BH_USB_AUDIO_ERR_UNSUPPORTED_FORMAT = -4,
    BH_USB_AUDIO_ERR_INVALID_ENDPOINT = -5,
    BH_USB_AUDIO_ERR_INVALID_ALT_SETTING = -6,
    BH_USB_AUDIO_ERR_NO_SPACE = -7,
    BH_USB_AUDIO_ERR_OVERFLOW = -8,
    BH_USB_AUDIO_ERR_BAD_STATE = -9,
    BH_USB_AUDIO_ERR_TIMEOUT = -10,
    BH_USB_AUDIO_ERR_CANCELLED = -11,
    BH_USB_AUDIO_ERR_STALLED = -12,
    BH_USB_AUDIO_ERR_DISCONNECTED = -13,
    BH_USB_AUDIO_ERR_STALE = -14,
    BH_USB_AUDIO_ERR_INCOMPLETE = -15,
    BH_USB_AUDIO_ERR_UNSUPPORTED = -16,
    BH_USB_AUDIO_ERR_BACKPRESSURE = -17,
    BH_USB_AUDIO_ERR_BUSY = -18,
    BH_USB_AUDIO_ERR_UNDERRUN = -19,
    BH_USB_AUDIO_ERR_FEEDBACK_UNSUPPORTED = -20
} bh_usb_audio_status_t;

const char *bh_usb_audio_status_string(bh_usb_audio_status_t status);

/* LE helpers. */
static inline uint16_t bh_usb_audio_read_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}
static inline uint32_t bh_usb_audio_read_le24(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16);
}
static inline uint32_t bh_usb_audio_read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Terminal descriptor parsed. */
typedef struct {
    uint8_t terminal_id;
    uint16_t terminal_type;
    uint8_t associated_terminal;
    uint8_t nr_channels;
    uint32_t channel_config;
    uint8_t name_string;
    bool valid;
} bh_usb_audio_terminal_t;

/* Feature unit parsed. */
typedef struct {
    uint8_t unit_id;
    uint8_t source_id;
    uint8_t control_size;
    uint32_t channel_controls[BH_USB_AUDIO_MAX_TERMINALS]; /* per channel, 0..N */
    uint8_t channel_count;
    uint32_t master_control;
    bool has_mute;
    bool has_volume;
    bool valid;
} bh_usb_audio_feature_unit_t;

/* Audio format (AS). */
typedef struct {
    uint8_t format_type;   /* 1 = PCM */
    uint8_t nr_channels;
    uint8_t subframe_size; /* bytes per sample slot */
    uint8_t bit_resolution; /* bits per sample */
    uint8_t sample_rate_type; /* 0 = continuous, 1..N discrete */
    uint32_t sample_rates[BH_USB_AUDIO_MAX_SAMPLE_RATES];
    uint8_t sample_rate_count;
    bool valid;
} bh_usb_audio_format_t;

/* Isochronous endpoint info. */
typedef struct {
    uint8_t endpoint_address;
    uint8_t endpoint_number;
    bool is_in;
    uint16_t max_packet_size;
    uint8_t interval;
    uint8_t sync_type;   /* NONE/ASYNC/ADAPTIVE/SYNC */
    uint8_t usage_type;  /* 0 data, 1 feedback, 2 implicit feedback */
    bool valid;
} bh_usb_audio_endpoint_t;

/* Alternate setting. */
typedef struct {
    uint8_t alternate_setting;
    uint8_t interface_number;
    bh_usb_audio_format_t format;
    bh_usb_audio_endpoint_t endpoint;
    bool has_endpoint;
    bool active; /* selected */
} bh_usb_audio_alt_setting_t;

/* Parsed device/interface binding. */
typedef struct {
    uint8_t ac_interface;
    uint8_t as_interface;
    bool ac_found;
    bool as_found;

    bh_usb_audio_terminal_t terminals[BH_USB_AUDIO_MAX_TERMINALS];
    uint8_t terminal_count;

    bh_usb_audio_feature_unit_t feature_units[BH_USB_AUDIO_MAX_FEATURE_UNITS];
    uint8_t feature_unit_count;

    bh_usb_audio_alt_setting_t alt_settings[BH_USB_AUDIO_MAX_ALT_SETTINGS];
    uint8_t alt_setting_count;
    uint8_t selected_alt;

    /* Current negotiated format. */
    uint32_t sample_rate;
    uint8_t channels;
    uint8_t bit_depth;

    /* Controls capability. */
    bool has_mute;
    bool has_volume;
    bool has_sampling_freq_control;

    uint32_t generation;
    bool connected;
} bh_usb_audio_device_t;

/* Transport completion for iso. */
typedef struct {
    uint64_t transaction_id;
    uint8_t endpoint_address;
    bh_usb_dir_t direction;
    bh_usb_audio_status_t status;
    size_t bytes_transferred;
    size_t length;
    size_t requested_length;
    uint32_t generation;
} bh_usb_audio_completion_t;

typedef struct {
    uint8_t endpoint_address;
    bh_usb_dir_t direction;
    const uint8_t *out_data;
    uint8_t *in_data;
    size_t length;
} bh_usb_audio_iso_request_t;

typedef struct {
    bh_usb_audio_status_t (*submit_iso)(void *ctx, const bh_usb_audio_iso_request_t *req,
                                       uint64_t txn_id, size_t *out_transferred);
    bh_usb_audio_status_t (*cancel)(void *ctx, uint64_t txn_id);
    bh_usb_audio_status_t (*reset_endpoint)(void *ctx, uint8_t ep);
    uint64_t (*now_ns)(void *ctx);
} bh_usb_audio_transport_ops_t;

/* Transfer slot state. */
typedef enum {
    BH_USB_AUDIO_TRANSFER_IDLE = 0,
    BH_USB_AUDIO_TRANSFER_SUBMITTED,
    BH_USB_AUDIO_TRANSFER_IN_PROGRESS,
    BH_USB_AUDIO_TRANSFER_CANCEL_PENDING,
    BH_USB_AUDIO_TRANSFER_COMPLETED,
    BH_USB_AUDIO_TRANSFER_CANCELLED,
    BH_USB_AUDIO_TRANSFER_FAILED,
    BH_USB_AUDIO_TRANSFER_RETIRING
} bh_usb_audio_transfer_state_t;

typedef struct {
    uint8_t *buffer;          /* caller-owned transfer buffer */
    size_t capacity_bytes;    /* max packet capacity */
    size_t used_bytes;        /* bytes in this transfer */

    bh_usb_audio_transfer_state_t state;
    uint64_t txn_id;
    uint32_t generation;
    size_t requested_bytes;
    size_t completed_bytes;
    uint64_t submit_ns;
    uint64_t deadline_ns;
    bool has_deadline;
    bool cancelled;
    bool cancellation_failed;
} bh_usb_audio_transfer_t;

/* Streaming engine. */
typedef struct {
    /* Format. */
    uint32_t sample_rate;
    uint8_t channels;
    uint8_t bit_depth;
    bool configured;
    bool running;

    /* Packet scheduling: accumulator for variable packet sizes (44.1). */
    uint32_t frame_accumulator; /* fractional frames * 10? We'll use phase. */
    uint32_t frames_per_packet_nominal; /* floor(sample_rate/1000) */

    /* PCM source ring provided by sink; engine reads from it. */
    /* We'll embed a reference to the sink's PCM storage via context. */

    /* Transfer slots. */
    bh_usb_audio_transfer_t transfers[BH_USB_AUDIO_MAX_OUTSTANDING_TRANSFERS];
    uint8_t transfer_count;
    uint8_t max_outstanding;

    /* Transport. */
    const bh_usb_audio_transport_ops_t *transport;
    void *transport_ctx;
    uint32_t generation;

    /* Timing. */
    uint64_t service_interval_ns;
    uint64_t timeout_ns;

    /* Counters. */
    uint64_t frames_submitted_total;   /* PCM frames submitted to USB */
    uint64_t packets_submitted;
    uint64_t bytes_submitted;
    uint64_t transfer_errors;
    uint64_t underruns;
    uint64_t dropped_frames;
    uint64_t stream_position_frames;

    /* Transaction id counter. */
    uint64_t txn_counter;

    /* Backpressure: number of free transfer slots. */
} bh_usb_audio_stream_t;

/* USB Audio sink context (implements bh_audio_sink_ops). */
typedef struct {
    /* Format. */
    bh_pcm_desc_t format;
    bool configured;
    bool running;

    /* PCM ring buffer (caller-owned). */
    int16_t *pcm_storage;
    size_t pcm_capacity_frames;
    size_t pcm_read_pos;
    size_t pcm_write_pos;
    size_t pcm_count;

    /* Stream engine. */
    bh_usb_audio_stream_t stream;

    /* Device binding (for controls). */
    bh_usb_audio_device_t *device;

    /* Counters. */
    uint64_t frames_written_total;

    /* Underrun tracking. */
    uint64_t underrun_count;
} bh_usb_audio_sink_ctx_t;

/* Sink ops (forward). */
bh_audio_status_t bh_usb_audio_sink_configure(void *ctx, const bh_pcm_desc_t *format);
bh_audio_status_t bh_usb_audio_sink_write(void *ctx, const int16_t *frames,
                                          size_t frame_count, size_t *frames_written);
size_t bh_usb_audio_sink_capacity(const void *ctx);
bh_audio_status_t bh_usb_audio_sink_start(void *ctx);
bh_audio_status_t bh_usb_audio_sink_stop(void *ctx);
bh_audio_status_t bh_usb_audio_sink_reset(void *ctx);

/* Init helper. */
bh_usb_audio_status_t bh_usb_audio_sink_ctx_init(
    bh_usb_audio_sink_ctx_t *ctx,
    int16_t *pcm_storage, size_t pcm_capacity_frames,
    const bh_usb_audio_transport_ops_t *transport, void *transport_ctx,
    bh_usb_audio_device_t *device,
    uint32_t max_outstanding,
    size_t max_packet_bytes);

/* Service/pump: prepare packets from PCM ring and submit to transport. */
bh_usb_audio_status_t bh_usb_audio_sink_service(bh_usb_audio_sink_ctx_t *ctx,
                                                uint64_t now_ns,
                                                size_t *frames_sent,
                                                size_t *packets_submitted);

/* Completion handler. */
bh_usb_audio_status_t bh_usb_audio_sink_on_completion(bh_usb_audio_sink_ctx_t *ctx,
                                                      const bh_usb_audio_completion_t *comp);

/* Tick for timeouts/cancellation. */
bh_usb_audio_status_t bh_usb_audio_sink_tick(bh_usb_audio_sink_ctx_t *ctx, uint64_t now_ns);

/* Cancel all outstanding transfers. */
bh_usb_audio_status_t bh_usb_audio_sink_cancel_all(bh_usb_audio_sink_ctx_t *ctx);

/* Build sink vtable. */
/* Caller fills bh_audio_sink_t.ops manually or use helper. */

/* Device binding / parsing. */
bh_usb_audio_status_t bh_usb_audio_parse_device(
    const uint8_t *config_buf, size_t config_len,
    bh_usb_audio_device_t *dev);

/* Find AC/AS interfaces and endpoints in config. */
bh_usb_audio_status_t bh_usb_audio_find_interfaces(
    const uint8_t *config_buf, size_t config_len,
    uint8_t *out_ac_iface, uint8_t *out_as_iface);

/* Validate endpoint. */
bh_usb_audio_status_t bh_usb_audio_validate_iso_endpoint(const bh_usb_endpoint_desc_t *ep,
                                                         uint8_t sync_mode_handled);

/* Alt setting selection. */
bh_usb_audio_status_t bh_usb_audio_select_alt_setting(bh_usb_audio_device_t *dev,
                                                    uint8_t alt_setting);

/* Controls (capability-aware). */
bh_usb_audio_status_t bh_usb_audio_set_mute(bh_usb_audio_device_t *dev, bool mute);
bh_usb_audio_status_t bh_usb_audio_set_volume(bh_usb_audio_device_t *dev, uint16_t volume);
bh_usb_audio_status_t bh_usb_audio_set_sampling_frequency(bh_usb_audio_device_t *dev,
                                                          uint32_t freq);

/* Disconnect/reconnect. */
void bh_usb_audio_device_disconnect(bh_usb_audio_device_t *dev);
bh_usb_audio_status_t bh_usb_audio_device_reconnect(bh_usb_audio_device_t *dev);

/* Packet size accounting for 44.1. */
uint32_t bh_usb_audio_packet_frames(uint32_t sample_rate, uint32_t *accumulator);

/* Manager. */
typedef struct {
    bh_usb_audio_device_t *devices[BH_USB_AUDIO_MAX_DEVICES];
    uint8_t count;
} bh_usb_audio_manager_t;

bh_usb_audio_status_t bh_usb_audio_manager_init(bh_usb_audio_manager_t *mgr);
bh_usb_audio_status_t bh_usb_audio_manager_add(bh_usb_audio_manager_t *mgr, bh_usb_audio_device_t *dev);
bh_usb_audio_status_t bh_usb_audio_manager_remove(bh_usb_audio_manager_t *mgr, bh_usb_audio_device_t *dev);

/* Stream helpers. */
bh_usb_audio_status_t bh_usb_audio_stream_init(bh_usb_audio_stream_t *stream,
                                               uint32_t sample_rate, uint8_t channels, uint8_t bit_depth,
                                               uint32_t max_outstanding,
                                               const bh_usb_audio_transport_ops_t *transport,
                                               void *transport_ctx, uint32_t generation,
                                               uint64_t timeout_ns, uint64_t service_interval_ns);
bh_usb_audio_status_t bh_usb_audio_stream_start(bh_usb_audio_stream_t *stream);
bh_usb_audio_status_t bh_usb_audio_stream_stop(bh_usb_audio_stream_t *stream);
bh_usb_audio_status_t bh_usb_audio_stream_cancel(bh_usb_audio_stream_t *stream);
bh_usb_audio_status_t bh_usb_audio_stream_on_completion(bh_usb_audio_stream_t *stream,
                                                        const bh_usb_audio_completion_t *comp);
bh_usb_audio_status_t bh_usb_audio_stream_tick(bh_usb_audio_stream_t *stream, uint64_t now_ns);

#ifdef __cplusplus
}
#endif

#endif /* BHARAT_DRIVER_USB_AUDIO_H */
