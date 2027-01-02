// SPDX-License-Identifier: MIT
#include "usb_audio_virtual.h"


static void vzero(void *p, size_t n) { uint8_t *b=(uint8_t*)p; for(size_t i=0;i<n;i++) b[i]=0; }
static void vcpy(void *d, const void *s, size_t n) { uint8_t *dd=(uint8_t*)d; const uint8_t *ss=(const uint8_t*)s; for(size_t i=0;i<n;i++) dd[i]=ss[i]; }

bh_usb_audio_status_t bh_usb_audio_virtual_init(bh_usb_audio_virtual_t *vdev, const bh_usb_audio_virtual_config_t *config) {
    if (!vdev || !config) return BH_USB_AUDIO_ERR_INVALID_ARG;
    vzero(vdev, sizeof(*vdev));
    vdev->pcm_storage = config->pcm_storage;
    vdev->pcm_capacity_bytes = config->pcm_capacity_bytes;
    vdev->packet_sizes = config->packet_size_storage;
    vdev->packet_size_capacity = config->packet_size_capacity;
    vdev->sample_rate = config->sample_rate ? config->sample_rate : 48000u;
    vdev->channels = config->channels ? config->channels : 2u;
    vdev->async_delay_ns = config->async_delay_ns;
    vdev->async_cancel_in_progress = config->async_cancel_in_progress;
    vdev->connected = true;
    vdev->generation = 1;
    return BH_USB_AUDIO_STATUS_OK;
}

void bh_usb_audio_virtual_disconnect(bh_usb_audio_virtual_t *vdev) {
    if (!vdev) return;
    vdev->connected = false;
    vdev->disconnects++;
}

bh_usb_audio_status_t bh_usb_audio_virtual_reconnect(bh_usb_audio_virtual_t *vdev) {
    if (!vdev) return BH_USB_AUDIO_ERR_INVALID_ARG;
    vdev->connected = true;
    vdev->generation++;
    return BH_USB_AUDIO_STATUS_OK;
}

bh_usb_audio_status_t bh_usb_audio_virtual_reset(bh_usb_audio_virtual_t *vdev) {
    if (!vdev) return BH_USB_AUDIO_ERR_INVALID_ARG;
    vdev->pcm_write_pos = 0;
    vdev->pcm_count = 0;
    vdev->packet_size_count = 0;
    vdev->packet_size_head = 0;
    vdev->total_frames_received = 0;
    vdev->total_packets_received = 0;
    vdev->dropped_frames = 0;
    vdev->transfer_errors = 0;
    vdev->stream_position_frames = 0;
    vdev->buffer_occupancy_frames = 0;
    for (size_t i=0;i<BH_USB_AUDIO_VIRTUAL_MAX_PENDING;i++){ vdev->pending_valid[i]=false; vdev->pending_cancelled[i]=false; }
    vdev->pending_head=0; vdev->pending_tail=0; vdev->pending_count=0;
    vdev->resets++;
    return BH_USB_AUDIO_STATUS_OK;
}

void bh_usb_audio_virtual_advance_ns(bh_usb_audio_virtual_t *vdev, uint64_t delta_ns) {
    if (!vdev) return;
    vdev->now_ns += delta_ns;
}

static bh_usb_audio_status_t v_submit_iso(void *ctx, const bh_usb_audio_iso_request_t *req,
                                          uint64_t txn_id, size_t *out_transferred) {
    bh_usb_audio_virtual_t *v = (bh_usb_audio_virtual_t *)ctx;
    if (!v || !req) return BH_USB_AUDIO_ERR_INVALID_ARG;
    if (out_transferred) *out_transferred = 0;
    if (!v->connected) return BH_USB_AUDIO_ERR_DISCONNECTED;

    if (v->inject_disconnect_next) {
        v->inject_disconnect_next = false;
        bh_usb_audio_virtual_disconnect(v);
        return BH_USB_AUDIO_ERR_DISCONNECTED;
    }
    if (v->inject_stall_next) {
        v->inject_stall_next = false;
        v->stalls++;
        return BH_USB_AUDIO_ERR_STALLED;
    }
    if (v->inject_status_next != BH_USB_AUDIO_STATUS_OK) {
        bh_usb_audio_status_t s = v->inject_status_next;
        v->inject_status_next = BH_USB_AUDIO_STATUS_OK;
        return s;
    }

    if (v->packet_sizes && v->packet_size_capacity > 0) {
        v->packet_sizes[v->packet_size_head % v->packet_size_capacity] = req->length;
        v->packet_size_head++;
        if (v->packet_size_count < v->packet_size_capacity) v->packet_size_count++;
    }

    size_t to_store = req->length;
    if (v->inject_short_transfer) {
        to_store = v->short_transfer_bytes;
        v->inject_short_transfer = false;
    }
    if (v->pcm_storage && v->pcm_capacity_bytes > 0) {
        size_t space = v->pcm_capacity_bytes - v->pcm_count;
        if (to_store > space) {
            size_t drop = to_store - space;
            v->dropped_frames += drop / (v->channels * 2u);
            to_store = space;
        }
        size_t first = v->pcm_capacity_bytes - v->pcm_write_pos;
        if (first > to_store) first = to_store;
        if (req->out_data) {
            vcpy(v->pcm_storage + v->pcm_write_pos, req->out_data, first);
            size_t second = to_store - first;
            if (second > 0) vcpy(v->pcm_storage, req->out_data + first, second);
        }
        v->pcm_write_pos = (v->pcm_write_pos + to_store) % v->pcm_capacity_bytes;
        v->pcm_count += to_store;
    }

    v->total_packets_received++;
    v->total_frames_received += to_store / (v->channels * 2u);
    v->stream_position_frames = v->total_frames_received;
    v->buffer_occupancy_frames = v->pcm_count / (v->channels * 2u);

    if (v->pending_count >= BH_USB_AUDIO_VIRTUAL_MAX_PENDING) {
        return BH_USB_AUDIO_ERR_NO_SPACE;
    }
    size_t idx = v->pending_tail;
    v->pending_valid[idx] = true;
    v->pending_cancelled[idx] = false;
    v->pending_ready_ns[idx] = v->now_ns + v->async_delay_ns;
    v->pending_comp[idx].transaction_id = txn_id;
    v->pending_comp[idx].endpoint_address = req->endpoint_address;
    v->pending_comp[idx].direction = req->direction;
    v->pending_comp[idx].status = BH_USB_AUDIO_STATUS_OK;
    v->pending_comp[idx].bytes_transferred = to_store;
    v->pending_comp[idx].length = req->length;
    v->pending_comp[idx].requested_length = req->length;
    v->pending_comp[idx].generation = v->generation;
    v->pending_tail = (v->pending_tail + 1) % BH_USB_AUDIO_VIRTUAL_MAX_PENDING;
    v->pending_count++;

    return BH_USB_AUDIO_STATUS_IN_PROGRESS;
}

static bh_usb_audio_status_t v_cancel(void *ctx, uint64_t txn_id) {
    bh_usb_audio_virtual_t *v = (bh_usb_audio_virtual_t *)ctx;
    if (!v) return BH_USB_AUDIO_ERR_INVALID_ARG;
    for (size_t i=0;i<BH_USB_AUDIO_VIRTUAL_MAX_PENDING;i++) {
        if (v->pending_valid[i] && v->pending_comp[i].transaction_id == txn_id) {
            if (v->async_cancel_in_progress) {
                v->pending_cancelled[i] = true;
                v->pending_comp[i].status = BH_USB_AUDIO_ERR_CANCELLED;
                return BH_USB_AUDIO_STATUS_IN_PROGRESS;
            } else {
                v->pending_valid[i] = false;
                v->pending_cancelled[i] = false;
                if (v->pending_count > 0) v->pending_count--;
                return BH_USB_AUDIO_STATUS_OK;
            }
        }
    }
    return BH_USB_AUDIO_ERR_STALE;
}

static bh_usb_audio_status_t v_reset_endpoint(void *ctx, uint8_t ep) {
    (void)ctx; (void)ep;
    return BH_USB_AUDIO_STATUS_OK;
}

static uint64_t v_now(void *ctx) {
    bh_usb_audio_virtual_t *v = (bh_usb_audio_virtual_t *)ctx;
    return v ? v->now_ns : 0;
}

static const bh_usb_audio_transport_ops_t v_ops = {
    .submit_iso = v_submit_iso,
    .cancel = v_cancel,
    .reset_endpoint = v_reset_endpoint,
    .now_ns = v_now
};

const bh_usb_audio_transport_ops_t *bh_usb_audio_virtual_transport_ops(void) {
    return &v_ops;
}

bh_usb_audio_status_t bh_usb_audio_virtual_step(bh_usb_audio_virtual_t *vdev) {
    (void)vdev;
    return BH_USB_AUDIO_STATUS_OK;
}

bool bh_usb_audio_virtual_take_completion(bh_usb_audio_virtual_t *vdev, uint64_t now_ns, bh_usb_audio_completion_t *out) {
    if (!vdev || !out) return false;
    for (size_t k=0;k<vdev->pending_count;k++) {
        size_t i = (vdev->pending_head + k) % BH_USB_AUDIO_VIRTUAL_MAX_PENDING;
        if (vdev->pending_valid[i] && vdev->pending_ready_ns[i] <= now_ns) {
            *out = vdev->pending_comp[i];
            vdev->pending_valid[i] = false;
            vdev->pending_cancelled[i] = false;
            if (i == vdev->pending_head) {
                vdev->pending_head = (vdev->pending_head + 1) % BH_USB_AUDIO_VIRTUAL_MAX_PENDING;
            }
            if (vdev->pending_count > 0) vdev->pending_count--;
            return true;
        }
    }
    return false;
}

bh_usb_audio_status_t bh_usb_audio_virtual_inject_completion(bh_usb_audio_virtual_t *vdev, const bh_usb_audio_completion_t *comp) {
    if (!vdev || !comp) return BH_USB_AUDIO_ERR_INVALID_ARG;
    if (vdev->pending_count >= BH_USB_AUDIO_VIRTUAL_MAX_PENDING) return BH_USB_AUDIO_ERR_NO_SPACE;
    size_t idx = vdev->pending_tail;
    vdev->pending_valid[idx] = true;
    vdev->pending_cancelled[idx] = false;
    vdev->pending_ready_ns[idx] = vdev->now_ns;
    vdev->pending_comp[idx] = *comp;
    vdev->pending_tail = (vdev->pending_tail + 1) % BH_USB_AUDIO_VIRTUAL_MAX_PENDING;
    vdev->pending_count++;
    return BH_USB_AUDIO_STATUS_OK;
}

size_t bh_usb_audio_virtual_packet_size_at(const bh_usb_audio_virtual_t *vdev, size_t index) {
    if (!vdev || !vdev->packet_sizes || index >= vdev->packet_size_count) return 0;
    size_t start = 0;
    if (vdev->packet_size_count == vdev->packet_size_capacity) {
        start = vdev->packet_size_head % vdev->packet_size_capacity;
    }
    return vdev->packet_sizes[(start + index) % vdev->packet_size_capacity];
}
size_t bh_usb_audio_virtual_packet_size_count(const bh_usb_audio_virtual_t *vdev) {
    return vdev ? vdev->packet_size_count : 0;
}
