// SPDX-License-Identifier: MIT
#include "usb_audio.h"

#include "bharat/stacks/media/audio/bh_audio_sink.h"
#include "bharat/stacks/media/audio/bh_pcm.h"

/* Local helpers. */
static void ua_memcpy(void *dst, const void *src, size_t size) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0u; i < size; ++i) d[i] = s[i];
}
static void ua_memzero(void *dst, size_t size) {
    uint8_t *b = (uint8_t *)dst;
    for (size_t i = 0u; i < size; ++i) b[i] = 0u;
}

const char *bh_usb_audio_status_string(bh_usb_audio_status_t status) {
    switch (status) {
        case BH_USB_AUDIO_STATUS_OK: return "OK";
        case BH_USB_AUDIO_STATUS_IN_PROGRESS: return "IN_PROGRESS";
        case BH_USB_AUDIO_ERR_INVALID_ARG: return "INVALID_ARG";
        case BH_USB_AUDIO_ERR_DESCRIPTOR: return "DESCRIPTOR";
        case BH_USB_AUDIO_ERR_NO_INTERFACE: return "NO_INTERFACE";
        case BH_USB_AUDIO_ERR_UNSUPPORTED_FORMAT: return "UNSUPPORTED_FORMAT";
        case BH_USB_AUDIO_ERR_INVALID_ENDPOINT: return "INVALID_ENDPOINT";
        case BH_USB_AUDIO_ERR_INVALID_ALT_SETTING: return "INVALID_ALT_SETTING";
        case BH_USB_AUDIO_ERR_NO_SPACE: return "NO_SPACE";
        case BH_USB_AUDIO_ERR_OVERFLOW: return "OVERFLOW";
        case BH_USB_AUDIO_ERR_BAD_STATE: return "BAD_STATE";
        case BH_USB_AUDIO_ERR_TIMEOUT: return "TIMEOUT";
        case BH_USB_AUDIO_ERR_CANCELLED: return "CANCELLED";
        case BH_USB_AUDIO_ERR_STALLED: return "STALLED";
        case BH_USB_AUDIO_ERR_DISCONNECTED: return "DISCONNECTED";
        case BH_USB_AUDIO_ERR_STALE: return "STALE";
        case BH_USB_AUDIO_ERR_INCOMPLETE: return "INCOMPLETE";
        case BH_USB_AUDIO_ERR_UNSUPPORTED: return "UNSUPPORTED";
        case BH_USB_AUDIO_ERR_BACKPRESSURE: return "BACKPRESSURE";
        case BH_USB_AUDIO_ERR_BUSY: return "BUSY";
        case BH_USB_AUDIO_ERR_UNDERRUN: return "UNDERRUN";
        case BH_USB_AUDIO_ERR_FEEDBACK_UNSUPPORTED: return "FEEDBACK_UNSUPPORTED";
        default: return "UNKNOWN";
    }
}

/* ---- Manager ---- */
bh_usb_audio_status_t bh_usb_audio_manager_init(bh_usb_audio_manager_t *mgr) {
    if (!mgr) return BH_USB_AUDIO_ERR_INVALID_ARG;
    ua_memzero(mgr, sizeof(*mgr));
    return BH_USB_AUDIO_STATUS_OK;
}
bh_usb_audio_status_t bh_usb_audio_manager_add(bh_usb_audio_manager_t *mgr, bh_usb_audio_device_t *dev) {
    if (!mgr || !dev) return BH_USB_AUDIO_ERR_INVALID_ARG;
    if (mgr->count >= BH_USB_AUDIO_MAX_DEVICES) return BH_USB_AUDIO_ERR_NO_SPACE;
    mgr->devices[mgr->count++] = dev;
    return BH_USB_AUDIO_STATUS_OK;
}
bh_usb_audio_status_t bh_usb_audio_manager_remove(bh_usb_audio_manager_t *mgr, bh_usb_audio_device_t *dev) {
    if (!mgr || !dev) return BH_USB_AUDIO_ERR_INVALID_ARG;
    for (uint8_t i = 0; i < mgr->count; i++) {
        if (mgr->devices[i] == dev) {
            for (uint8_t j = i; j + 1 < mgr->count; j++) mgr->devices[j] = mgr->devices[j+1];
            mgr->devices[--mgr->count] = NULL;
            return BH_USB_AUDIO_STATUS_OK;
        }
    }
    return BH_USB_AUDIO_ERR_INVALID_ARG;
}

/* ---- Packet frames accounting ---- */
uint32_t bh_usb_audio_packet_frames(uint32_t sample_rate, uint32_t *accumulator) {
    if (accumulator == NULL) return sample_rate / 1000u;
    uint32_t frames = sample_rate / 1000u;
    uint32_t rem = sample_rate % 1000u;
    *accumulator += rem;
    if (*accumulator >= 1000u) {
        frames += 1u;
        *accumulator -= 1000u;
    }
    return frames;
}

/* ---- Device parsing ---- */
static void ua_zero_device(bh_usb_audio_device_t *dev) {
    ua_memzero(dev, sizeof(*dev));
}

bh_usb_audio_status_t bh_usb_audio_parse_device(const uint8_t *config_buf, size_t config_len,
                                                bh_usb_audio_device_t *dev) {
    if (!config_buf || !dev) return BH_USB_AUDIO_ERR_INVALID_ARG;
    ua_zero_device(dev);

    size_t offset = 0;
    bool in_as = false;
    int current_as_alt = -1;
    while (offset < config_len) {
        if (offset + 2 > config_len) break;
        uint8_t blen = config_buf[offset];
        if (blen == 0 || offset + blen > config_len) break;
        uint8_t btype = config_buf[offset+1];

        if (btype == 4) { /* interface */
            if (blen < 9) { offset += blen; continue; }
            uint8_t iface_class = config_buf[offset+5];
            uint8_t subclass = config_buf[offset+6];
            uint8_t iface_num = config_buf[offset+2];
            uint8_t alt = config_buf[offset+3];
            if (iface_class == BH_USB_AUDIO_CLASS && subclass == BH_USB_AUDIO_SUBCLASS_AC) {
                dev->ac_interface = iface_num;
                dev->ac_found = true;
                in_as = false;
                current_as_alt = -1;
            } else if (iface_class == BH_USB_AUDIO_CLASS && subclass == BH_USB_AUDIO_SUBCLASS_AS) {
                dev->as_interface = iface_num;
                dev->as_found = true;
                in_as = true;
                if (dev->alt_setting_count < BH_USB_AUDIO_MAX_ALT_SETTINGS) {
                    bh_usb_audio_alt_setting_t *as = &dev->alt_settings[dev->alt_setting_count++];
                    ua_memzero(as, sizeof(*as));
                    as->interface_number = iface_num;
                    as->alternate_setting = alt;
                    current_as_alt = (int)dev->alt_setting_count - 1;
                } else {
                    current_as_alt = -1;
                }
            } else {
                in_as = false;
                current_as_alt = -1;
            }
        } else if (btype == BH_USB_AUDIO_CS_INTERFACE) {
            if (offset + 3 > config_len) { offset += blen; continue; }
            uint8_t subtype = config_buf[offset+2];
            if (!in_as) {
                if (subtype == BH_USB_AUDIO_AC_INPUT_TERMINAL && blen >= 12) {
                    if (dev->terminal_count < BH_USB_AUDIO_MAX_TERMINALS) {
                        bh_usb_audio_terminal_t *t = &dev->terminals[dev->terminal_count++];
                        ua_memzero(t, sizeof(*t));
                        t->terminal_id = config_buf[offset+3];
                        t->terminal_type = bh_usb_audio_read_le16(&config_buf[offset+4]);
                        t->associated_terminal = config_buf[offset+6];
                        t->nr_channels = config_buf[offset+7];
                        t->channel_config = bh_usb_audio_read_le16(&config_buf[offset+8]);
                        t->name_string = config_buf[offset+11];
                        t->valid = true;
                    }
                } else if (subtype == BH_USB_AUDIO_AC_OUTPUT_TERMINAL && blen >= 9) {
                    if (dev->terminal_count < BH_USB_AUDIO_MAX_TERMINALS) {
                        bh_usb_audio_terminal_t *t = &dev->terminals[dev->terminal_count++];
                        ua_memzero(t, sizeof(*t));
                        t->terminal_id = config_buf[offset+3];
                        t->terminal_type = bh_usb_audio_read_le16(&config_buf[offset+4]);
                        t->associated_terminal = config_buf[offset+6];
                        t->valid = true;
                    }
                } else if (subtype == BH_USB_AUDIO_AC_FEATURE_UNIT && blen >= 7) {
                    if (dev->feature_unit_count < BH_USB_AUDIO_MAX_FEATURE_UNITS) {
                        bh_usb_audio_feature_unit_t *fu = &dev->feature_units[dev->feature_unit_count++];
                        ua_memzero(fu, sizeof(*fu));
                        fu->unit_id = config_buf[offset+3];
                        fu->source_id = config_buf[offset+4];
                        fu->control_size = config_buf[offset+5];
                        if (fu->control_size == 0) fu->control_size = 1;
                        fu->master_control = config_buf[offset+6];
                        fu->has_mute = (fu->master_control & BH_USB_AUDIO_FU_MUTE) != 0;
                        fu->has_volume = (fu->master_control & BH_USB_AUDIO_FU_VOLUME) != 0;
                        size_t pos = 7;
                        uint8_t ch = 0;
                        while (pos + fu->control_size <= (size_t)blen - 1 && ch < BH_USB_AUDIO_MAX_TERMINALS) {
                            uint32_t ctrl = 0;
                            for (uint8_t k = 0; k < fu->control_size && k < 4; k++) {
                                ctrl |= ((uint32_t)config_buf[offset+pos+k]) << (8*k);
                            }
                            fu->channel_controls[ch] = ctrl;
                            if (ctrl & BH_USB_AUDIO_FU_MUTE) fu->has_mute = true;
                            if (ctrl & BH_USB_AUDIO_FU_VOLUME) fu->has_volume = true;
                            ch++;
                            pos += fu->control_size;
                        }
                        fu->channel_count = ch;
                        fu->valid = true;
                        if (fu->has_mute) dev->has_mute = true;
                        if (fu->has_volume) dev->has_volume = true;
                    }
                }
            } else {
                if (current_as_alt >= 0 && current_as_alt < (int)dev->alt_setting_count) {
                    bh_usb_audio_alt_setting_t *as = &dev->alt_settings[current_as_alt];
                    if (subtype == BH_USB_AUDIO_AS_GENERAL && blen >= 7) {
                        /* bTerminalLink, bDelay, wFormatTag */
                    } else if (subtype == BH_USB_AUDIO_AS_FORMAT_TYPE && blen >= 8) {
                        as->format.format_type = config_buf[offset+3];
                        as->format.nr_channels = config_buf[offset+4];
                        as->format.subframe_size = config_buf[offset+5];
                        as->format.bit_resolution = config_buf[offset+6];
                        uint8_t sam_type = config_buf[offset+7];
                        as->format.sample_rate_type = sam_type;
                        size_t pos = 8;
                        uint8_t count = 0;
                        if (sam_type == 0) {
                            if (pos + 3 <= (size_t)blen) {
                                as->format.sample_rates[0] = bh_usb_audio_read_le24(&config_buf[offset+pos]);
                                as->format.sample_rate_count = 1;
                            }
                        } else {
                            for (uint8_t i = 0; i < sam_type && count < BH_USB_AUDIO_MAX_SAMPLE_RATES; i++) {
                                if (pos + 3 <= (size_t)blen) {
                                    as->format.sample_rates[count++] = bh_usb_audio_read_le24(&config_buf[offset+pos]);
                                    pos += 3;
                                }
                            }
                            as->format.sample_rate_count = count;
                        }
                        as->format.valid = true;
                    }
                }
            }
        } else if (btype == 5) { /* endpoint descriptor */
            if (in_as && current_as_alt >= 0 && current_as_alt < (int)dev->alt_setting_count) {
                bh_usb_audio_alt_setting_t *as = &dev->alt_settings[current_as_alt];
                if (blen >= 7) {
                    uint8_t addr = config_buf[offset+2];
                    uint8_t attr = config_buf[offset+3];
                    uint16_t mps = bh_usb_audio_read_le16(&config_buf[offset+4]);
                    uint8_t interval = config_buf[offset+6];
                    uint8_t transfer_type = attr & 0x03;
                    if (transfer_type == 1) { /* isochronous */
                        as->endpoint.endpoint_address = addr;
                        as->endpoint.endpoint_number = addr & 0x0F;
                        as->endpoint.is_in = (addr & 0x80) != 0;
                        as->endpoint.max_packet_size = mps & 0x07FF;
                        as->endpoint.interval = interval;
                        as->endpoint.sync_type = (attr >> 2) & 0x03;
                        as->endpoint.usage_type = (attr >> 4) & 0x03;
                        as->endpoint.valid = true;
                        as->has_endpoint = true;
                    }
                }
            }
        }
        offset += blen;
    }

    if (!dev->ac_found || !dev->as_found) return BH_USB_AUDIO_ERR_NO_INTERFACE;

    /* default selected alt = alt setting 0 */
    dev->selected_alt = 0;
    for (uint8_t i = 0; i < dev->alt_setting_count; i++) {
        if (dev->alt_settings[i].alternate_setting == 0) {
            dev->selected_alt = i;
            break;
        }
    }
    dev->connected = true;
    dev->generation = 1;
    return BH_USB_AUDIO_STATUS_OK;
}

bh_usb_audio_status_t bh_usb_audio_find_interfaces(const uint8_t *config_buf, size_t config_len,
                                                  uint8_t *out_ac_iface, uint8_t *out_as_iface) {
    if (!config_buf || !out_ac_iface || !out_as_iface) return BH_USB_AUDIO_ERR_INVALID_ARG;
    bh_usb_audio_device_t dev;
    bh_usb_audio_status_t st = bh_usb_audio_parse_device(config_buf, config_len, &dev);
    if (st != BH_USB_AUDIO_STATUS_OK) return st;
    *out_ac_iface = dev.ac_interface;
    *out_as_iface = dev.as_interface;
    return BH_USB_AUDIO_STATUS_OK;
}

/* Note: validate_iso_endpoint above expects bh_usb_endpoint_desc_t (from descriptor). 
   But our endpoint is bh_usb_audio_endpoint_t. Provide overload-like function for audio endpoint. */
bh_usb_audio_status_t bh_usb_audio_validate_audio_endpoint(const bh_usb_audio_endpoint_t *ep) {
    if (!ep || !ep->valid) return BH_USB_AUDIO_ERR_INVALID_ARG;
    /* isochronous transfer type is implicit; check sync type handled */
    if (ep->sync_type == BH_USB_AUDIO_SYNC_ASYNC) {
        return BH_USB_AUDIO_ERR_FEEDBACK_UNSUPPORTED;
    }
    if (ep->usage_type != 0) {
        return BH_USB_AUDIO_ERR_UNSUPPORTED;
    }
    if (ep->max_packet_size == 0 || ep->max_packet_size > BH_USB_AUDIO_MAX_PACKET_BYTES) {
        return BH_USB_AUDIO_ERR_INVALID_ENDPOINT;
    }
    return BH_USB_AUDIO_STATUS_OK;
}

bh_usb_audio_status_t bh_usb_audio_select_alt_setting(bh_usb_audio_device_t *dev, uint8_t alt_setting) {
    if (!dev) return BH_USB_AUDIO_ERR_INVALID_ARG;
    int idx = -1;
    for (uint8_t i = 0; i < dev->alt_setting_count; i++) {
        if (dev->alt_settings[i].alternate_setting == alt_setting) { idx = i; break; }
    }
    if (idx < 0) return BH_USB_AUDIO_ERR_INVALID_ALT_SETTING;
    bh_usb_audio_alt_setting_t *as = &dev->alt_settings[idx];
    if (alt_setting != 0) {
        /* validate format */
        if (!as->format.valid) return BH_USB_AUDIO_ERR_UNSUPPORTED_FORMAT;
        if (as->format.format_type != BH_USB_AUDIO_FORMAT_TYPE_I) return BH_USB_AUDIO_ERR_UNSUPPORTED_FORMAT;
        if (as->format.bit_resolution != BH_USB_AUDIO_SUPPORTED_BITS) return BH_USB_AUDIO_ERR_UNSUPPORTED_FORMAT;
        if (as->format.nr_channels != 1 && as->format.nr_channels != 2) return BH_USB_AUDIO_ERR_UNSUPPORTED_FORMAT;
        /* sample rate */
        bool rate_ok = false;
        for (uint8_t i = 0; i < as->format.sample_rate_count; i++) {
            if (as->format.sample_rates[i] == 44100u || as->format.sample_rates[i] == 48000u) {
                /* check requested? We accept if any supported rate present */
                rate_ok = true;
            }
        }
        if (as->format.sample_rate_count == 0) rate_ok = true; /* continuous */
        if (!rate_ok) return BH_USB_AUDIO_ERR_UNSUPPORTED_FORMAT;

        if (as->has_endpoint) {
            bh_usb_audio_status_t v = bh_usb_audio_validate_audio_endpoint(&as->endpoint);
            if (v != BH_USB_AUDIO_STATUS_OK) return v;
        }
        /* set negotiated format from first sample rate */
        if (as->format.sample_rate_count > 0) dev->sample_rate = as->format.sample_rates[0];
        else dev->sample_rate = 48000u;
        dev->channels = as->format.nr_channels;
        dev->bit_depth = as->format.bit_resolution;
    }
    dev->selected_alt = (uint8_t)idx;
    return BH_USB_AUDIO_STATUS_OK;
}

/* Controls */
bh_usb_audio_status_t bh_usb_audio_set_mute(bh_usb_audio_device_t *dev, bool mute) {
    (void)mute;
    if (!dev || !dev->connected) return BH_USB_AUDIO_ERR_INVALID_ARG;
    if (!dev->has_mute) return BH_USB_AUDIO_ERR_UNSUPPORTED;
    return BH_USB_AUDIO_STATUS_OK;
}
bh_usb_audio_status_t bh_usb_audio_set_volume(bh_usb_audio_device_t *dev, uint16_t volume) {
    (void)volume;
    if (!dev || !dev->connected) return BH_USB_AUDIO_ERR_INVALID_ARG;
    if (!dev->has_volume) return BH_USB_AUDIO_ERR_UNSUPPORTED;
    return BH_USB_AUDIO_STATUS_OK;
}
bh_usb_audio_status_t bh_usb_audio_set_sampling_frequency(bh_usb_audio_device_t *dev, uint32_t freq) {
    (void)freq;
    if (!dev || !dev->connected) return BH_USB_AUDIO_ERR_INVALID_ARG;
    if (!dev->has_sampling_freq_control) return BH_USB_AUDIO_ERR_UNSUPPORTED;
    return BH_USB_AUDIO_STATUS_OK;
}

void bh_usb_audio_device_disconnect(bh_usb_audio_device_t *dev) {
    if (!dev) return;
    dev->connected = false;
}
bh_usb_audio_status_t bh_usb_audio_device_reconnect(bh_usb_audio_device_t *dev) {
    if (!dev) return BH_USB_AUDIO_ERR_INVALID_ARG;
    dev->connected = true;
    dev->generation++;
    return BH_USB_AUDIO_STATUS_OK;
}

/* ---- Stream ---- */
bh_usb_audio_status_t bh_usb_audio_stream_init(bh_usb_audio_stream_t *stream,
                                               uint32_t sample_rate, uint8_t channels, uint8_t bit_depth,
                                               uint32_t max_outstanding,
                                               const bh_usb_audio_transport_ops_t *transport,
                                               void *transport_ctx, uint32_t generation,
                                               uint64_t timeout_ns, uint64_t service_interval_ns) {
    if (!stream || !transport) return BH_USB_AUDIO_ERR_INVALID_ARG;
    if (channels != 1 && channels != 2) return BH_USB_AUDIO_ERR_INVALID_ARG;
    if (sample_rate != 44100u && sample_rate != 48000u) return BH_USB_AUDIO_ERR_UNSUPPORTED_FORMAT;
    ua_memzero(stream, sizeof(*stream));
    stream->sample_rate = sample_rate;
    stream->channels = channels;
    stream->bit_depth = bit_depth;
    stream->configured = true;
    stream->max_outstanding = (max_outstanding == 0 || max_outstanding > BH_USB_AUDIO_MAX_OUTSTANDING_TRANSFERS)
                                ? BH_USB_AUDIO_MAX_OUTSTANDING_TRANSFERS : max_outstanding;
    stream->transport = transport;
    stream->transport_ctx = transport_ctx;
    stream->generation = generation;
    stream->timeout_ns = timeout_ns;
    stream->service_interval_ns = service_interval_ns;
    stream->frames_per_packet_nominal = sample_rate / 1000u;
    for (uint32_t i = 0; i < stream->max_outstanding; i++) {
        stream->transfers[i].state = BH_USB_AUDIO_TRANSFER_IDLE;
    }
    return BH_USB_AUDIO_STATUS_OK;
}
bh_usb_audio_status_t bh_usb_audio_stream_start(bh_usb_audio_stream_t *stream) {
    if (!stream || !stream->configured) return BH_USB_AUDIO_ERR_BAD_STATE;
    stream->running = true;
    return BH_USB_AUDIO_STATUS_OK;
}
bh_usb_audio_status_t bh_usb_audio_stream_stop(bh_usb_audio_stream_t *stream) {
    if (!stream) return BH_USB_AUDIO_ERR_INVALID_ARG;
    stream->running = false;
    return BH_USB_AUDIO_STATUS_OK;
}
bh_usb_audio_status_t bh_usb_audio_stream_cancel(bh_usb_audio_stream_t *stream) {
    if (!stream) return BH_USB_AUDIO_ERR_INVALID_ARG;
    stream->running = false;
    /* cancel outstanding */
    for (uint32_t i = 0; i < stream->max_outstanding; i++) {
        bh_usb_audio_transfer_t *t = &stream->transfers[i];
        if (t->state == BH_USB_AUDIO_TRANSFER_IN_PROGRESS || t->state == BH_USB_AUDIO_TRANSFER_SUBMITTED) {
            t->state = BH_USB_AUDIO_TRANSFER_CANCEL_PENDING;
            t->cancelled = true;
            if (stream->transport->cancel) {
                bh_usb_audio_status_t c = stream->transport->cancel(stream->transport_ctx, t->txn_id);
                if (c == BH_USB_AUDIO_STATUS_OK) {
                    t->state = BH_USB_AUDIO_TRANSFER_CANCELLED;
                }
            }
        }
    }
    return BH_USB_AUDIO_STATUS_OK;
}

bh_usb_audio_status_t bh_usb_audio_stream_on_completion(bh_usb_audio_stream_t *stream,
                                                        const bh_usb_audio_completion_t *comp) {
    if (!stream || !comp) return BH_USB_AUDIO_ERR_INVALID_ARG;
    for (uint32_t i = 0; i < stream->max_outstanding; i++) {
        bh_usb_audio_transfer_t *t = &stream->transfers[i];
        if (t->txn_id != 0 && t->txn_id == comp->transaction_id) {
            /* validate generation */
            if (t->generation != comp->generation) {
                return BH_USB_AUDIO_ERR_STALE;
            }
            if (comp->status == BH_USB_AUDIO_STATUS_OK) {
                if (comp->bytes_transferred > t->requested_bytes) {
                    return BH_USB_AUDIO_ERR_OVERFLOW;
                }
                t->completed_bytes = comp->bytes_transferred;
                t->state = BH_USB_AUDIO_TRANSFER_COMPLETED;
                /* mark idle for reuse */
                t->state = BH_USB_AUDIO_TRANSFER_IDLE;
                t->txn_id = 0;
                t->used_bytes = 0;
                t->cancelled = false;
                t->cancellation_failed = false;
                stream->frames_submitted_total += (comp->bytes_transferred / (stream->channels * 2u));
                stream->bytes_submitted += comp->bytes_transferred;
                stream->packets_submitted++;
                stream->stream_position_frames = stream->frames_submitted_total;
            } else if (comp->status == BH_USB_AUDIO_ERR_CANCELLED) {
                t->state = BH_USB_AUDIO_TRANSFER_CANCELLED;
                t->state = BH_USB_AUDIO_TRANSFER_IDLE;
                t->txn_id = 0;
                t->used_bytes = 0;
                t->cancelled = false;
            } else {
                t->state = BH_USB_AUDIO_TRANSFER_FAILED;
                t->state = BH_USB_AUDIO_TRANSFER_IDLE;
                t->txn_id = 0;
                t->used_bytes = 0;
                stream->transfer_errors++;
            }
            return BH_USB_AUDIO_STATUS_OK;
        }
    }
    /* stale/duplicate: txn not found */
    return BH_USB_AUDIO_ERR_STALE;
}

bh_usb_audio_status_t bh_usb_audio_stream_tick(bh_usb_audio_stream_t *stream, uint64_t now_ns) {
    if (!stream) return BH_USB_AUDIO_ERR_INVALID_ARG;
    for (uint32_t i = 0; i < stream->max_outstanding; i++) {
        bh_usb_audio_transfer_t *t = &stream->transfers[i];
        if ((t->state == BH_USB_AUDIO_TRANSFER_IN_PROGRESS || t->state == BH_USB_AUDIO_TRANSFER_SUBMITTED) && t->has_deadline) {
            if (now_ns > t->deadline_ns) {
                t->state = BH_USB_AUDIO_TRANSFER_FAILED;
                t->state = BH_USB_AUDIO_TRANSFER_IDLE;
                t->txn_id = 0;
                t->used_bytes = 0;
                stream->transfer_errors++;
            }
        }
    }
    return BH_USB_AUDIO_STATUS_OK;
}

/* ---- Sink ctx ---- */
bh_usb_audio_status_t bh_usb_audio_sink_ctx_init(bh_usb_audio_sink_ctx_t *ctx,
    int16_t *pcm_storage, size_t pcm_capacity_frames,
    const bh_usb_audio_transport_ops_t *transport, void *transport_ctx,
    bh_usb_audio_device_t *device,
    uint32_t max_outstanding, size_t max_packet_bytes) {
    if (!ctx || !pcm_storage || pcm_capacity_frames == 0 || !transport) return BH_USB_AUDIO_ERR_INVALID_ARG;
    ua_memzero(ctx, sizeof(*ctx));
    ctx->pcm_storage = pcm_storage;
    ctx->pcm_capacity_frames = pcm_capacity_frames;
    ctx->device = device;
    if (max_packet_bytes == 0 || max_packet_bytes > BH_USB_AUDIO_MAX_PACKET_BYTES) max_packet_bytes = BH_USB_AUDIO_MAX_PACKET_BYTES;
    bh_usb_audio_status_t st = bh_usb_audio_stream_init(&ctx->stream, 48000, 2, 16,
        max_outstanding, transport, transport_ctx, device ? device->generation : 1,
        1000000000ULL, 1000000ULL);
    /* sample rate/channels will be set on configure */
    ctx->stream.configured = false;
    ctx->stream.running = false;
    return st;
}

/* Sink ops */
bh_audio_status_t bh_usb_audio_sink_configure(void *ctxp, const bh_pcm_desc_t *format) {
    bh_usb_audio_sink_ctx_t *ctx = (bh_usb_audio_sink_ctx_t *)ctxp;
    if (!ctx || !format) return BH_AUDIO_ERR_INVALID_ARGUMENT;
    if (!bh_pcm_desc_is_valid(format) || format->format != BH_PCM_FORMAT_S16_LE) return BH_AUDIO_ERR_UNSUPPORTED;
    if (format->sample_rate != 44100u && format->sample_rate != 48000u) return BH_AUDIO_ERR_UNSUPPORTED;
    if (format->channels != 1 && format->channels != 2) return BH_AUDIO_ERR_UNSUPPORTED;
    /* preserve caller-owned transfer buffers across reinit */
    uint8_t *saved_buf[BH_USB_AUDIO_MAX_OUTSTANDING_TRANSFERS];
    size_t saved_cap[BH_USB_AUDIO_MAX_OUTSTANDING_TRANSFERS];
    for (uint32_t i = 0; i < ctx->stream.max_outstanding; i++) {
        saved_buf[i] = ctx->stream.transfers[i].buffer;
        saved_cap[i] = ctx->stream.transfers[i].capacity_bytes;
    }
    const bh_usb_audio_transport_ops_t *transport = ctx->stream.transport;
    void *tctx = ctx->stream.transport_ctx;
    uint32_t gen = ctx->stream.generation;
    uint32_t maxout = ctx->stream.max_outstanding;
    uint64_t timeout = ctx->stream.timeout_ns;
    uint64_t svc = ctx->stream.service_interval_ns;
    bh_usb_audio_status_t st = bh_usb_audio_stream_init(&ctx->stream, format->sample_rate, format->channels, 16,
        maxout, transport, tctx, gen, timeout, svc);
    if (st != BH_USB_AUDIO_STATUS_OK) return BH_AUDIO_ERR_UNSUPPORTED;
    for (uint32_t i = 0; i < ctx->stream.max_outstanding; i++) {
        ctx->stream.transfers[i].buffer = saved_buf[i];
        ctx->stream.transfers[i].capacity_bytes = saved_cap[i];
    }
    ctx->format = *format;
    ctx->configured = true;
    ctx->running = false;
    ctx->pcm_read_pos = 0; ctx->pcm_write_pos = 0; ctx->pcm_count = 0;
    return BH_AUDIO_OK;
}
bh_audio_status_t bh_usb_audio_sink_write(void *ctxp, const int16_t *frames,
                                          size_t frame_count, size_t *frames_written) {
    bh_usb_audio_sink_ctx_t *ctx = (bh_usb_audio_sink_ctx_t *)ctxp;
    if (!frames_written) return BH_AUDIO_ERR_INVALID_ARGUMENT;
    *frames_written = 0;
    if (!ctx || !ctx->configured) return BH_AUDIO_ERR_STATE;
    if (!ctx->running) return BH_AUDIO_ERR_STATE;
    if (frames == NULL && frame_count > 0) return BH_AUDIO_ERR_INVALID_ARGUMENT;
    size_t free_frames = ctx->pcm_capacity_frames - ctx->pcm_count;
    size_t accept = frame_count;
    if (accept > free_frames) accept = free_frames;
    if (accept == 0) {
        if (frame_count > 0) return BH_AUDIO_ERR_AGAIN;
        return BH_AUDIO_OK;
    }
    const size_t channels = (size_t)ctx->format.channels;
    size_t first = ctx->pcm_capacity_frames - ctx->pcm_write_pos;
    if (first > accept) first = accept;
    ua_memcpy(ctx->pcm_storage + ctx->pcm_write_pos * channels, frames,
              first * channels * sizeof(int16_t));
    size_t second = accept - first;
    if (second > 0) {
        ua_memcpy(ctx->pcm_storage, frames + first * channels,
                  second * channels * sizeof(int16_t));
    }
    ctx->pcm_write_pos = (ctx->pcm_write_pos + accept) % ctx->pcm_capacity_frames;
    ctx->pcm_count += accept;
    ctx->frames_written_total += accept;
    *frames_written = accept;
    return BH_AUDIO_OK;
}
size_t bh_usb_audio_sink_capacity(const void *ctxp) {
    const bh_usb_audio_sink_ctx_t *ctx = (const bh_usb_audio_sink_ctx_t *)ctxp;
    if (!ctx || !ctx->configured) return 0;
    return ctx->pcm_capacity_frames - ctx->pcm_count;
}
bh_audio_status_t bh_usb_audio_sink_start(void *ctxp) {
    bh_usb_audio_sink_ctx_t *ctx = (bh_usb_audio_sink_ctx_t *)ctxp;
    if (!ctx || !ctx->configured) return BH_AUDIO_ERR_STATE;
    ctx->running = true;
    bh_usb_audio_stream_start(&ctx->stream);
    return BH_AUDIO_OK;
}
bh_audio_status_t bh_usb_audio_sink_stop(void *ctxp) {
    bh_usb_audio_sink_ctx_t *ctx = (bh_usb_audio_sink_ctx_t *)ctxp;
    if (!ctx) return BH_AUDIO_ERR_INVALID_ARGUMENT;
    ctx->running = false;
    bh_usb_audio_stream_stop(&ctx->stream);
    return BH_AUDIO_OK;
}
bh_audio_status_t bh_usb_audio_sink_reset(void *ctxp) {
    bh_usb_audio_sink_ctx_t *ctx = (bh_usb_audio_sink_ctx_t *)ctxp;
    if (!ctx) return BH_AUDIO_ERR_INVALID_ARGUMENT;
    ctx->pcm_read_pos = 0; ctx->pcm_write_pos = 0; ctx->pcm_count = 0;
    ctx->running = false;
    ctx->frames_written_total = 0;
    ctx->underrun_count = 0;
    bh_usb_audio_stream_stop(&ctx->stream);
    return BH_AUDIO_OK;
}

/* Service: prepare packets from PCM ring and submit. */
bh_usb_audio_status_t bh_usb_audio_sink_service(bh_usb_audio_sink_ctx_t *ctx, uint64_t now_ns,
                                                size_t *frames_sent, size_t *packets_submitted) {
    if (frames_sent) *frames_sent = 0;
    if (packets_submitted) *packets_submitted = 0;
    if (!ctx || !ctx->configured) return BH_AUDIO_ERR_INVALID_ARGUMENT;
    if (!ctx->running) return BH_AUDIO_OK;
    size_t fsent = 0, psub = 0;
    uint32_t accum = ctx->stream.frame_accumulator;
    /* loop over free transfer slots */
    for (;;) {
        /* find free slot */
        int slot = -1;
        for (uint32_t i = 0; i < ctx->stream.max_outstanding; i++) {
            if (ctx->stream.transfers[i].state == BH_USB_AUDIO_TRANSFER_IDLE) { slot = (int)i; break; }
        }
        if (slot < 0) break; /* backpressure: no free slot */
        if (ctx->pcm_count == 0) {
            ctx->underrun_count++;
            ctx->stream.underruns++;
            break;
        }
        uint32_t pkt_frames = bh_usb_audio_packet_frames(ctx->stream.sample_rate, &accum);
        if (pkt_frames == 0) pkt_frames = 1;
        if (ctx->pcm_count < pkt_frames) {
            /* underrun: not enough frames for a full packet */
            ctx->underrun_count++;
            ctx->stream.underruns++;
            break;
        }
        /* copy pkt_frames from PCM ring into transfer buffer */
        /* find a transfer buffer */
        uint8_t *buf = NULL;
        size_t bufcap = 0;
        if (ctx->stream.transfers[slot].buffer) {
            buf = ctx->stream.transfers[slot].buffer;
            bufcap = ctx->stream.transfers[slot].capacity_bytes;
        }
        /* We didn't store transfer buffers in stream slots necessarily. Use ctx transfer buffers? */
        /* For simplicity, require slot.buffer set. If null, skip. */
        if (!buf) break;
        const size_t channels = (size_t)ctx->format.channels;
        size_t frame_bytes = channels * sizeof(int16_t);
        size_t total_bytes = (size_t)pkt_frames * frame_bytes;
        if (total_bytes > bufcap) total_bytes = bufcap;
        /* read from pcm ring */
        size_t first = ctx->pcm_capacity_frames - ctx->pcm_read_pos;
        if (first > pkt_frames) first = pkt_frames;
        ua_memcpy(buf, ctx->pcm_storage + ctx->pcm_read_pos * channels, first * channels * sizeof(int16_t));
        size_t second = pkt_frames - first;
        if (second > 0) {
            ua_memcpy(buf + first * frame_bytes, ctx->pcm_storage, second * channels * sizeof(int16_t));
        }
        /* update ring read */
        ctx->pcm_read_pos = (ctx->pcm_read_pos + pkt_frames) % ctx->pcm_capacity_frames;
        ctx->pcm_count -= pkt_frames;
        if (ctx->pcm_count == 0) { ctx->pcm_read_pos = 0; ctx->pcm_write_pos = 0; }

        /* submit */
        bh_usb_audio_transfer_t *t = &ctx->stream.transfers[slot];
        t->buffer = buf;
        t->capacity_bytes = bufcap;
        t->used_bytes = total_bytes;
        t->state = BH_USB_AUDIO_TRANSFER_SUBMITTED;
        t->requested_bytes = total_bytes;
        t->completed_bytes = 0;
        t->submit_ns = now_ns;
        t->deadline_ns = now_ns + ctx->stream.timeout_ns;
        t->has_deadline = true;
        t->cancelled = false;
        t->cancellation_failed = false;
        t->generation = ctx->stream.generation;
        t->txn_id = ++ctx->stream.txn_counter;
        if (t->txn_id == 0) t->txn_id = ++ctx->stream.txn_counter;

        bh_usb_audio_iso_request_t req;
        req.endpoint_address = 0x01; /* default; could be from device */
        req.direction = BH_USB_DIR_OUT;
        req.out_data = buf;
        req.in_data = NULL;
        req.length = total_bytes;
        /* if device selected alt endpoint, use it */
        if (ctx->device && ctx->device->alt_setting_count > 0) {
            uint8_t si = ctx->device->selected_alt;
            if (si < ctx->device->alt_setting_count && ctx->device->alt_settings[si].has_endpoint) {
                req.endpoint_address = ctx->device->alt_settings[si].endpoint.endpoint_address;
            }
        }

        size_t out_transferred = 0;
        bh_usb_audio_status_t st = ctx->stream.transport->submit_iso(ctx->stream.transport_ctx, &req, t->txn_id, &out_transferred);
        if (st == BH_USB_AUDIO_STATUS_IN_PROGRESS) {
            t->state = BH_USB_AUDIO_TRANSFER_IN_PROGRESS;
        } else if (st == BH_USB_AUDIO_STATUS_OK) {
            t->state = BH_USB_AUDIO_TRANSFER_COMPLETED;
            t->completed_bytes = (out_transferred == 0) ? total_bytes : out_transferred;
            t->state = BH_USB_AUDIO_TRANSFER_IDLE;
            t->txn_id = 0;
            t->used_bytes = 0;
            ctx->stream.frames_submitted_total += pkt_frames;
            ctx->stream.bytes_submitted += total_bytes;
            ctx->stream.packets_submitted++;
        } else {
            t->state = BH_USB_AUDIO_TRANSFER_FAILED;
            t->state = BH_USB_AUDIO_TRANSFER_IDLE;
            t->txn_id = 0;
            t->used_bytes = 0;
            ctx->stream.transfer_errors++;
            /* stop on error? continue */
        }
        fsent += pkt_frames;
        psub++;
        ctx->stream.frame_accumulator = accum;
        ctx->stream.stream_position_frames = ctx->stream.frames_submitted_total;
    }
    ctx->stream.frame_accumulator = accum;
    if (frames_sent) *frames_sent = fsent;
    if (packets_submitted) *packets_submitted = psub;
    return BH_USB_AUDIO_STATUS_OK;
}

bh_usb_audio_status_t bh_usb_audio_sink_on_completion(bh_usb_audio_sink_ctx_t *ctx, const bh_usb_audio_completion_t *comp) {
    if (!ctx) return BH_USB_AUDIO_ERR_INVALID_ARG;
    bh_usb_audio_status_t r = bh_usb_audio_stream_on_completion(&ctx->stream, comp);
    return r;
}
bh_usb_audio_status_t bh_usb_audio_sink_tick(bh_usb_audio_sink_ctx_t *ctx, uint64_t now_ns) {
    if (!ctx) return BH_USB_AUDIO_ERR_INVALID_ARG;
    return bh_usb_audio_stream_tick(&ctx->stream, now_ns);
}
bh_usb_audio_status_t bh_usb_audio_sink_cancel_all(bh_usb_audio_sink_ctx_t *ctx) {
    if (!ctx) return BH_USB_AUDIO_ERR_INVALID_ARG;
    return bh_usb_audio_stream_cancel(&ctx->stream);
}

/* validate_iso_endpoint (descriptor version) placeholder */
bh_usb_audio_status_t bh_usb_audio_validate_iso_endpoint(const bh_usb_endpoint_desc_t *ep, uint8_t sync_mode_handled) {
    (void)ep; (void)sync_mode_handled;
    return BH_USB_AUDIO_STATUS_OK;
}
