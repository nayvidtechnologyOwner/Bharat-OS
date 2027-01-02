/* SPDX-License-Identifier: MIT */
#include "nvme_block_device.h"

#include "lib/base/string.h"
#include "nvme_queue.h"
#include "nvme_block.h"

#define NVME_ADAPTER_TIMEOUT_NS 5000000000ULL

static const block_driver_ops_t nvme_block_driver_ops = {
    .probe = NULL,
    .start = NULL,
    .stop = NULL,
    .get_caps = NULL,
    .open_channel = nvme_adapter_open_channel,
    .close_channel = nvme_adapter_close_channel,
    .submit = nvme_adapter_submit,
    .submit_batch = nvme_adapter_submit_batch,
    .poll_completions = nvme_adapter_poll_completions,
    .cancel = nvme_adapter_cancel,
    .flush = nvme_adapter_flush_driver,
    .discard = NULL,
    .reset = nvme_adapter_reset_driver,
};

/* ------------------------------------------------------------------ */
/* Internal helpers                                                    */
/* ------------------------------------------------------------------ */

static bh_partition_status_t io_status_to_partition(io_status_t st)
{
    switch (st) {
        case IO_STATUS_OK:
            return BH_PARTITION_OK;
        case IO_STATUS_INVALID_ARGUMENT:
            return BH_PARTITION_ERR_INVALID_ARGUMENT;
        case IO_STATUS_NOT_SUPPORTED:
            return BH_PARTITION_ERR_UNSUPPORTED;
        case IO_STATUS_NOT_READY:
            return BH_PARTITION_ERR_IO;
        case IO_STATUS_QUEUE_FULL:
            return BH_PARTITION_ERR_IO;
        case IO_STATUS_TIMEOUT:
            return BH_PARTITION_ERR_IO;
        case IO_STATUS_CANCELLED:
            return BH_PARTITION_ERR_IO;
        case IO_STATUS_IO_ERROR:
            return BH_PARTITION_ERR_IO;
        case IO_STATUS_DEVICE_REMOVED:
            return BH_PARTITION_ERR_DEVICE_REMOVED;
        case IO_STATUS_PERMISSION_DENIED:
            return BH_PARTITION_ERR_READ_ONLY;
        default:
            return BH_PARTITION_ERR_IO;
    }
}

static uint32_t max_blocks_per_command(const nvme_block_adapter_ctx_t *ctx)
{
    uint32_t bs = ctx->geo.block_size;
    uint32_t maxb = (2U * ctx->page_size) / bs;
    if (maxb == 0U) {
        maxb = 1U;
    }
    if (ctx->geo.max_transfer_bytes != 0U) {
        uint32_t t = ctx->geo.max_transfer_bytes / bs;
        if (t != 0U && t < maxb) {
            maxb = t;
        }
    }
    if (maxb == 0U) {
        maxb = 1U;
    }
    return maxb;
}

static io_status_t sync_one(nvme_block_adapter_ctx_t *ctx,
                           nvme_block_op_t *op,
                           uint32_t byte_len,
                           bool is_read,
                           void *bounce)
{
    uint16_t cid = 0U;
    uint64_t start_ns = ctx->backend.ops->now_ns(ctx->backend.ctx);
    if (ctx->backend.ops->sync_for_device(ctx->backend.ctx, byte_len) !=
        NVME_QUEUE_OK) {
        return IO_STATUS_IO_ERROR;
    }
    nvme_queue_result_t qst = nvme_queue_submit(ctx->queue, &op->command,
                                                start_ns, NULL, &cid);
    if (qst == NVME_QUEUE_ERR_FULL) {
        return IO_STATUS_QUEUE_FULL;
    }
    if (qst == NVME_QUEUE_ERR_DEVICE_REMOVED) {
        return IO_STATUS_DEVICE_REMOVED;
    }
    if (qst != NVME_QUEUE_OK) {
        return IO_STATUS_IO_ERROR;
    }

    while ((ctx->backend.ops->now_ns(ctx->backend.ctx) - start_ns) <
           NVME_ADAPTER_TIMEOUT_NS) {
        nvme_completion_t cqe;
        uint16_t pcid = 0U;
        nvme_request_state_t state = NVME_REQ_FREE;
        nvme_queue_result_t r = nvme_queue_poll(ctx->queue, &cqe, &pcid, &state);
        if (r == NVME_QUEUE_EMPTY) {
            r = ctx->backend.ops->progress(ctx->backend.ctx);
            if (r == NVME_QUEUE_ERR_DEVICE_REMOVED) {
                return IO_STATUS_DEVICE_REMOVED;
            }
            if (r != NVME_QUEUE_OK) {
                return IO_STATUS_IO_ERROR;
            }
            continue;
        }
        if (r != NVME_QUEUE_OK) {
            return IO_STATUS_IO_ERROR;
        }
        if (pcid != cid) {
            /* Completion for another command; continue draining. */
            continue;
        }
        if (ctx->backend.ops->sync_for_cpu(ctx->backend.ctx, byte_len) !=
            NVME_QUEUE_OK) {
            return IO_STATUS_IO_ERROR;
        }
        if (state != NVME_REQ_COMPLETED) {
            /* Failed/cancelled/timeout. */
            if (state == NVME_REQ_FAILED || state == NVME_REQ_TIMED_OUT ||
                state == NVME_REQ_CANCELLED) {
                uint8_t sct = nvme_cqe_status_type(&cqe);
                uint8_t sc = nvme_cqe_status_code(&cqe);
                bool dnr = nvme_cqe_dnr(&cqe);
                (void)dnr;
                return nvme_status_to_io_status(sct, sc, dnr);
            }
            continue;
        }
        uint8_t sct = nvme_cqe_status_type(&cqe);
        uint8_t sc = nvme_cqe_status_code(&cqe);
        bool dnr = nvme_cqe_dnr(&cqe);
        io_status_t ios = nvme_status_to_io_status(sct, sc, dnr);
        if (ios == IO_STATUS_OK && is_read && byte_len > 0U) {
            memcpy(bounce, ctx->dma_host, byte_len);
        }
        return ios;
    }
    return IO_STATUS_TIMEOUT;
}

/* ------------------------------------------------------------------ */
/* Public adapter API                                                  */
/* ------------------------------------------------------------------ */

io_status_t nvme_block_adapter_init(nvme_block_adapter_ctx_t *ctx,
                                    const nvme_block_adapter_config_t *cfg)
{
    if (!ctx || !cfg || !nvme_backend_is_valid(&cfg->backend) ||
        !cfg->queue || !cfg->geometry || !cfg->dma_host ||
        cfg->dma_length == 0U || cfg->page_size == 0U) {
        return IO_STATUS_INVALID_ARGUMENT;
    }
    if (cfg->geometry->block_size == 0U ||
        cfg->geometry->block_count == 0U ||
        cfg->geometry->block_count >
            UINT64_MAX / cfg->geometry->block_size ||
        (cfg->geometry->max_transfer_bytes != 0U &&
         cfg->geometry->max_transfer_bytes < cfg->geometry->block_size) ||
        cfg->dma_length < cfg->geometry->block_size ||
        cfg->page_size < NVME_DMA_PAGE_MIN ||
        cfg->page_size > NVME_DMA_PAGE_MAX ||
        (cfg->page_size & (cfg->page_size - 1U)) != 0U) {
        return IO_STATUS_INVALID_ARGUMENT;
    }
    memset(ctx, 0, sizeof(*ctx));
    ctx->backend = cfg->backend;
    ctx->queue = cfg->queue;
    ctx->geo = *cfg->geometry;
    ctx->dma_base = cfg->dma_base;
    ctx->dma_host = cfg->dma_host;
    ctx->dma_length = cfg->dma_length;
    ctx->page_size = cfg->page_size;
    ctx->generation = cfg->generation;
    ctx->removed = false;
    ctx->outstanding = 0U;

    if (ctx->backend.ops->prepare_dma(ctx->backend.ctx, ctx->dma_base,
                                      ctx->dma_host, ctx->dma_length) !=
        NVME_QUEUE_OK) {
        memset(ctx, 0, sizeof(*ctx));
        return IO_STATUS_IO_ERROR;
    }

    ctx->bh_dev.block_size = ctx->geo.block_size;
    ctx->bh_dev.capacity_blocks = ctx->geo.block_count;
    ctx->bh_dev.read_only = ctx->geo.read_only;
    ctx->bh_dev.generation = ctx->generation;
    ctx->bh_dev.removed = false;
    ctx->bh_dev.read_blocks = nvme_adapter_bh_read;
    ctx->bh_dev.write_blocks = nvme_adapter_bh_write;
    ctx->bh_dev.flush = nvme_adapter_bh_flush;
    ctx->bh_dev.ctx = ctx;

    ctx->blk_dev.id = 0U;
    ctx->blk_dev.name = "nvme";
    ctx->blk_dev.ops = NULL;
    ctx->blk_dev.driver_context = ctx;
    ctx->blk_dev.caps.media_class = IO_MEDIA_SSD_NVME;
    ctx->blk_dev.caps.transport = IO_TRANSPORT_PCI;
    ctx->blk_dev.caps.logical_block_size = ctx->geo.block_size;
    ctx->blk_dev.caps.physical_block_size = ctx->geo.block_size;
    ctx->blk_dev.caps.capacity_bytes = ctx->geo.block_count *
                                     ctx->geo.block_size;
    ctx->blk_dev.caps.max_transfer_bytes = ctx->geo.max_transfer_bytes;
    ctx->blk_dev.caps.read_only = ctx->geo.read_only;
    ctx->blk_dev.caps.flush_supported = ctx->geo.flush_supported;
    ctx->blk_dev.state = IO_DEV_STATE_READY;
    ctx->blk_dev.role = IO_DEVICE_ROLE_DATA;

    ctx->blk_dev.ops = &nvme_block_driver_ops;

    return IO_STATUS_OK;
}

io_status_t nvme_block_adapter_remove(nvme_block_adapter_ctx_t *ctx)
{
    if (!ctx) {
        return IO_STATUS_INVALID_ARGUMENT;
    }
    if (ctx->backend.ops->remove(ctx->backend.ctx) != NVME_QUEUE_OK) {
        return IO_STATUS_IO_ERROR;
    }
    ctx->removed = true;
    ctx->bh_dev.removed = true;
    ctx->blk_dev.state = IO_DEV_STATE_REMOVED;
    return IO_STATUS_OK;
}

io_status_t nvme_block_adapter_reset(nvme_block_adapter_ctx_t *ctx)
{
    if (!ctx) {
        return IO_STATUS_INVALID_ARGUMENT;
    }
    if (ctx->backend.ops->reset(ctx->backend.ctx) != NVME_QUEUE_OK) {
        ctx->io_blocked = true;
        ctx->blk_dev.state = IO_DEV_STATE_ERROR;
        return IO_STATUS_IO_ERROR;
    }
    if (nvme_queue_get_state(ctx->queue) == NVME_QUEUE_STATE_QUIESCED &&
        nvme_queue_reset_cleanup(ctx->queue) != NVME_QUEUE_OK) {
        ctx->io_blocked = true;
        ctx->blk_dev.state = IO_DEV_STATE_ERROR;
        return IO_STATUS_IO_ERROR;
    }
    if (nvme_queue_get_state(ctx->queue) != NVME_QUEUE_STATE_ACTIVE ||
        nvme_queue_outstanding(ctx->queue) != 0U) {
        ctx->io_blocked = true;
        ctx->blk_dev.state = IO_DEV_STATE_ERROR;
        return IO_STATUS_IO_ERROR;
    }
    ctx->outstanding = 0U;
    ctx->io_blocked = false;
    ctx->blk_dev.state = IO_DEV_STATE_READY;
    /* Clear block op state. */
    uint32_t i;
    for (i = 0U; i < 64U; ++i) {
        ctx->blk_pending_active[i] = false;
        ctx->blk_comp_count = 0U;
    }
    ctx->blk_comp_head = 0U;
    ctx->blk_comp_tail = 0U;
    return IO_STATUS_OK;
}

bh_block_device_t *nvme_block_adapter_bh_device(nvme_block_adapter_ctx_t *ctx)
{
    return ctx ? &ctx->bh_dev : NULL;
}

block_device_t *nvme_block_adapter_block_device(nvme_block_adapter_ctx_t *ctx)
{
    return ctx ? &ctx->blk_dev : NULL;
}

bh_partition_status_t nvme_adapter_bh_read(void *ctx, uint64_t lba,
                                           uint32_t count, void *buf)
{
    nvme_block_adapter_ctx_t *a = (nvme_block_adapter_ctx_t *)ctx;
    if (!a || !buf) {
        return BH_PARTITION_ERR_INVALID_ARGUMENT;
    }
    if (a->removed) {
        return BH_PARTITION_ERR_DEVICE_REMOVED;
    }
    if (a->io_blocked || nvme_queue_outstanding(a->queue) != 0U) {
        return BH_PARTITION_ERR_IO;
    }
    if (count == 0U) {
        return BH_PARTITION_ERR_INVALID_ARGUMENT;
    }
    if (lba >= a->geo.block_count) {
        return BH_PARTITION_ERR_OUT_OF_RANGE;
    }
    if ((uint64_t)count > a->geo.block_count - lba) {
        return BH_PARTITION_ERR_OUT_OF_RANGE;
    }
    if (a->outstanding != 0U) {
        return BH_PARTITION_ERR_IO;
    }
    a->outstanding = 1U;

    uint32_t bs = a->geo.block_size;
    uint32_t maxc = max_blocks_per_command(a);
    uint64_t remaining = count;
    uint64_t cur_lba = lba;
    uint8_t *cur_buf = (uint8_t *)buf;
    bh_partition_status_t result = BH_PARTITION_OK;

    while (remaining > 0U) {
        uint32_t chunk = (remaining > maxc) ? maxc : (uint32_t)remaining;
        uint32_t byte_len = chunk * bs;

        if (byte_len > a->dma_length) {
            result = BH_PARTITION_ERR_INVALID_ARGUMENT;
            break;
        }

        io_request_t req;
        memset(&req, 0, sizeof(req));
        req.id = (io_request_id_t)(a->generation * 1000003ULL + cur_lba + 1ULL);
        req.opcode = IO_OP_READ;
        req.lba = cur_lba;
        req.block_count = chunk;
        req.flags = IO_REQ_SYNC;

        nvme_block_op_t op;
        memset(&op, 0, sizeof(op));
        io_status_t st = nvme_block_prepare(&a->geo, &req, &op);
        if (st != IO_STATUS_OK) {
            result = io_status_to_partition(st);
            break;
        }

        nvme_data_descriptor_t desc;
        memset(&desc, 0, sizeof(desc));
        nvme_codec_status_t cst = nvme_data_descriptor_init(&desc, a->dma_host, a->dma_base, 0U,
                                                           byte_len, a->page_size);
        if (cst != NVME_CODEC_OK) {
            result = BH_PARTITION_ERR_INVALID_ARGUMENT;
            break;
        }
        st = nvme_block_attach_dma(&op, &desc, a->page_size);
        if (st != IO_STATUS_OK) {
            result = io_status_to_partition(st);
            break;
        }

        io_status_t ios = sync_one(a, &op, byte_len, true, cur_buf);
        if (ios != IO_STATUS_OK) {
            result = io_status_to_partition(ios);
            break;
        }

        cur_lba += chunk;
        cur_buf += byte_len;
        remaining -= chunk;
    }

    a->io_blocked = nvme_queue_outstanding(a->queue) != 0U;
    if (a->io_blocked) {
        a->blk_dev.state = IO_DEV_STATE_ERROR;
    }
    a->outstanding = 0U;
    return result;
}

bh_partition_status_t nvme_adapter_bh_write(void *ctx, uint64_t lba,
                                            uint32_t count, const void *buf)
{
    nvme_block_adapter_ctx_t *a = (nvme_block_adapter_ctx_t *)ctx;
    if (!a || !buf) {
        return BH_PARTITION_ERR_INVALID_ARGUMENT;
    }
    if (a->removed) {
        return BH_PARTITION_ERR_DEVICE_REMOVED;
    }
    if (a->io_blocked || nvme_queue_outstanding(a->queue) != 0U) {
        return BH_PARTITION_ERR_IO;
    }
    if (count == 0U) {
        return BH_PARTITION_ERR_INVALID_ARGUMENT;
    }
    if (a->geo.read_only) {
        return BH_PARTITION_ERR_READ_ONLY;
    }
    if (lba >= a->geo.block_count) {
        return BH_PARTITION_ERR_OUT_OF_RANGE;
    }
    if ((uint64_t)count > a->geo.block_count - lba) {
        return BH_PARTITION_ERR_OUT_OF_RANGE;
    }
    if (a->outstanding != 0U) {
        return BH_PARTITION_ERR_IO;
    }
    a->outstanding = 1U;

    uint32_t bs = a->geo.block_size;
    uint32_t maxc = max_blocks_per_command(a);
    uint64_t remaining = count;
    uint64_t cur_lba = lba;
    const uint8_t *cur_buf = (const uint8_t *)buf;
    bh_partition_status_t result = BH_PARTITION_OK;

    while (remaining > 0U) {
        uint32_t chunk = (remaining > maxc) ? maxc : (uint32_t)remaining;
        uint32_t byte_len = chunk * bs;

        if (byte_len > a->dma_length) {
            result = BH_PARTITION_ERR_INVALID_ARGUMENT;
            break;
        }

        memcpy(a->dma_host, cur_buf, byte_len);

        io_request_t req;
        memset(&req, 0, sizeof(req));
        req.id = (io_request_id_t)(a->generation * 1000003ULL + cur_lba + 2ULL);
        req.opcode = IO_OP_WRITE;
        req.lba = cur_lba;
        req.block_count = chunk;
        req.flags = IO_REQ_SYNC;

        nvme_block_op_t op;
        memset(&op, 0, sizeof(op));
        io_status_t st = nvme_block_prepare(&a->geo, &req, &op);
        if (st != IO_STATUS_OK) {
            result = io_status_to_partition(st);
            break;
        }

        nvme_data_descriptor_t desc;
        memset(&desc, 0, sizeof(desc));
        nvme_codec_status_t cst = nvme_data_descriptor_init(&desc, a->dma_host, a->dma_base, 0U,
                                                           byte_len, a->page_size);
        if (cst != NVME_CODEC_OK) {
            result = BH_PARTITION_ERR_INVALID_ARGUMENT;
            break;
        }
        st = nvme_block_attach_dma(&op, &desc, a->page_size);
        if (st != IO_STATUS_OK) {
            result = io_status_to_partition(st);
            break;
        }

        io_status_t ios = sync_one(a, &op, byte_len, false, NULL);
        if (ios != IO_STATUS_OK) {
            result = io_status_to_partition(ios);
            break;
        }

        cur_lba += chunk;
        cur_buf += byte_len;
        remaining -= chunk;
    }

    a->io_blocked = nvme_queue_outstanding(a->queue) != 0U;
    if (a->io_blocked) {
        a->blk_dev.state = IO_DEV_STATE_ERROR;
    }
    a->outstanding = 0U;
    return result;
}

bh_partition_status_t nvme_adapter_bh_flush(void *ctx)
{
    nvme_block_adapter_ctx_t *a = (nvme_block_adapter_ctx_t *)ctx;
    if (!a) {
        return BH_PARTITION_ERR_INVALID_ARGUMENT;
    }
    if (a->removed) {
        return BH_PARTITION_ERR_DEVICE_REMOVED;
    }
    if (a->io_blocked || nvme_queue_outstanding(a->queue) != 0U) {
        return BH_PARTITION_ERR_IO;
    }
    if (a->outstanding != 0U) {
        return BH_PARTITION_ERR_IO;
    }
    a->outstanding = 1U;

    io_request_t req;
    memset(&req, 0, sizeof(req));
    req.id = (io_request_id_t)(a->generation * 1000003ULL + 999ULL);
    req.opcode = IO_OP_FLUSH;
    req.block_count = 0U;
    req.lba = 0U;
    req.flags = IO_REQ_SYNC;

    nvme_block_op_t op;
    memset(&op, 0, sizeof(op));
    io_status_t st = nvme_block_prepare(&a->geo, &req, &op);
    if (st != IO_STATUS_OK) {
        a->io_blocked = nvme_queue_outstanding(a->queue) != 0U;
        a->outstanding = 0U;
        return io_status_to_partition(st);
    }

    io_status_t ios = sync_one(a, &op, 0U, false, NULL);
    a->io_blocked = nvme_queue_outstanding(a->queue) != 0U;
    if (a->io_blocked) {
        a->blk_dev.state = IO_DEV_STATE_ERROR;
    }
    a->outstanding = 0U;
    return io_status_to_partition(ios);
}

/* ------------------------------------------------------------------ */
/* Block driver ops callbacks                                          */
/* ------------------------------------------------------------------ */

io_status_t nvme_adapter_open_channel(void *driver_ctx,
                                     const io_channel_config_t *config,
                                     void **out_channel)
{
    (void)config;
    if (!driver_ctx || !out_channel) {
        return IO_STATUS_INVALID_ARGUMENT;
    }
    *out_channel = driver_ctx;
    return IO_STATUS_OK;
}

io_status_t nvme_adapter_close_channel(void *channel)
{
    (void)channel;
    return IO_STATUS_OK;
}

io_status_t nvme_adapter_submit(void *channel, const io_request_t *request)
{
    if (!channel || !request) {
        return IO_STATUS_INVALID_ARGUMENT;
    }
    nvme_block_adapter_ctx_t *a = (nvme_block_adapter_ctx_t *)channel;
    if (a->removed) {
        return IO_STATUS_DEVICE_REMOVED;
    }
    /* Find a free slot. */
    uint32_t i;
    for (i = 0U; i < 64U; ++i) {
        if (!a->blk_pending_active[i]) {
            a->blk_pending[i] = *request;
            a->blk_pending_active[i] = true;
            return IO_STATUS_OK;
        }
    }
    return IO_STATUS_QUEUE_FULL;
}

io_status_t nvme_adapter_submit_batch(void *channel, const io_request_t *requests,
                                     uint32_t request_count,
                                     uint32_t *accepted_count)
{
    if (accepted_count) {
        *accepted_count = 0U;
    }
    if (!channel || !requests) {
        return IO_STATUS_INVALID_ARGUMENT;
    }
    uint32_t acc = 0U;
    for (uint32_t i = 0U; i < request_count; ++i) {
        io_status_t st = nvme_adapter_submit(channel, &requests[i]);
        if (st != IO_STATUS_OK) {
            return st;
        }
        ++acc;
    }
    if (accepted_count) {
        *accepted_count = acc;
    }
    return IO_STATUS_OK;
}

io_status_t nvme_adapter_poll_completions(void *channel,
                                          io_completion_t *completions,
                                          uint32_t capacity,
                                          uint32_t *completion_count)
{
    if (!channel || !completions || !completion_count) {
        return IO_STATUS_INVALID_ARGUMENT;
    }
    *completion_count = 0U;
    nvme_block_adapter_ctx_t *a = (nvme_block_adapter_ctx_t *)channel;

    /* Process active requests. */
    for (uint32_t i = 0U; i < 64U; ++i) {
        if (!a->blk_pending_active[i]) {
            continue;
        }
        io_request_t *req = &a->blk_pending[i];
        io_status_t st = IO_STATUS_OK;
        uint32_t transferred = req->block_count;

        if (req->opcode == IO_OP_READ) {
            void *buf = NULL;
            if (req->segment_count > 0U && req->segments) {
                buf = (void *)(uintptr_t)req->segments[0].phys_addr;
            } else {
                buf = (void *)(uintptr_t)req->buffer_cap;
            }
            if (!buf) {
                st = IO_STATUS_INVALID_ARGUMENT;
                transferred = 0U;
            } else {
                bh_partition_status_t pr = nvme_adapter_bh_read(a, req->lba,
                                                               req->block_count,
                                                               buf);
                if (pr != BH_PARTITION_OK) {
                    st = IO_STATUS_IO_ERROR;
                    transferred = 0U;
                }
            }
        } else if (req->opcode == IO_OP_WRITE) {
            const void *buf = NULL;
            if (req->segment_count > 0U && req->segments) {
                buf = (const void *)(uintptr_t)req->segments[0].phys_addr;
            } else {
                buf = (const void *)(uintptr_t)req->buffer_cap;
            }
            if (!buf) {
                st = IO_STATUS_INVALID_ARGUMENT;
                transferred = 0U;
            } else {
                bh_partition_status_t pr = nvme_adapter_bh_write(a, req->lba,
                                                                 req->block_count,
                                                                 buf);
                if (pr != BH_PARTITION_OK) {
                    st = IO_STATUS_IO_ERROR;
                    transferred = 0U;
                }
            }
        } else if (req->opcode == IO_OP_FLUSH) {
            bh_partition_status_t pr = nvme_adapter_bh_flush(a);
            if (pr != BH_PARTITION_OK) {
                st = IO_STATUS_IO_ERROR;
            }
            transferred = 0U;
        } else {
            st = IO_STATUS_NOT_SUPPORTED;
            transferred = 0U;
        }

        a->blk_pending_active[i] = false;

        if (a->blk_comp_count < 64U) {
            io_completion_t comp;
            memset(&comp, 0, sizeof(comp));
            comp.id = req->id;
            comp.device_id = req->device_id;
            comp.status = st;
            comp.transferred_blocks = transferred;
            comp.completion_cookie = req->completion_cookie;
            a->blk_completions[a->blk_comp_tail] = comp;
            a->blk_comp_tail = (a->blk_comp_tail + 1U) % 64U;
            ++a->blk_comp_count;
        }
    }

    uint32_t count = 0U;
    while (count < capacity && a->blk_comp_count > 0U) {
        completions[count] = a->blk_completions[a->blk_comp_head];
        a->blk_comp_head = (a->blk_comp_head + 1U) % 64U;
        --a->blk_comp_count;
        ++count;
    }
    *completion_count = count;
    return IO_STATUS_OK;
}

io_status_t nvme_adapter_cancel(void *channel, io_request_id_t request_id)
{
    if (!channel) {
        return IO_STATUS_INVALID_ARGUMENT;
    }
    nvme_block_adapter_ctx_t *a = (nvme_block_adapter_ctx_t *)channel;
    for (uint32_t i = 0U; i < 64U; ++i) {
        if (a->blk_pending_active[i] &&
            a->blk_pending[i].id == request_id) {
            a->blk_pending_active[i] = false;
            if (a->blk_comp_count < 64U) {
                io_completion_t comp;
                memset(&comp, 0, sizeof(comp));
                comp.id = request_id;
                comp.device_id = a->blk_pending[i].device_id;
                comp.status = IO_STATUS_CANCELLED;
                comp.transferred_blocks = 0U;
                comp.completion_cookie = a->blk_pending[i].completion_cookie;
                a->blk_completions[a->blk_comp_tail] = comp;
                a->blk_comp_tail = (a->blk_comp_tail + 1U) % 64U;
                ++a->blk_comp_count;
            }
            return IO_STATUS_OK;
        }
    }
    return IO_STATUS_INVALID_ARGUMENT;
}

io_status_t nvme_adapter_flush_driver(void *channel, io_request_id_t request_id)
{
    if (!channel) {
        return IO_STATUS_INVALID_ARGUMENT;
    }
    io_request_t req;
    memset(&req, 0, sizeof(req));
    req.id = request_id;
    req.opcode = IO_OP_FLUSH;
    req.block_count = 0U;
    return nvme_adapter_submit(channel, &req);
}

io_status_t nvme_adapter_reset_driver(void *driver_ctx)
{
    if (!driver_ctx) {
        return IO_STATUS_INVALID_ARGUMENT;
    }
    nvme_block_adapter_ctx_t *a = (nvme_block_adapter_ctx_t *)driver_ctx;
    return nvme_block_adapter_reset(a);
}
