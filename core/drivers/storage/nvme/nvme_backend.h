/* SPDX-License-Identifier: MIT */
#ifndef BHARATOS_NVME_BACKEND_H
#define BHARATOS_NVME_BACKEND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "nvme_queue.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Transport execution contract for the portable NVMe queue and block layers.
 * The backend owns device execution and DMA visibility; queue indexing and
 * command construction remain in the portable engine.
 */
typedef struct nvme_backend_ops {
    uint64_t (*now_ns)(void *ctx);
    nvme_queue_result_t (*prepare_dma)(void *ctx, uint64_t dma_address,
                                       void *cpu_address, size_t length);
    nvme_queue_result_t (*progress)(void *ctx);
    nvme_queue_result_t (*sync_for_device)(void *ctx, size_t length);
    nvme_queue_result_t (*sync_for_cpu)(void *ctx, size_t length);
    /* Success means controller DMA is stopped and queue reset is safe. */
    nvme_queue_result_t (*reset)(void *ctx);
    nvme_queue_result_t (*remove)(void *ctx);
} nvme_backend_ops_t;

typedef struct nvme_backend {
    const nvme_backend_ops_t *ops;
    void *ctx;
} nvme_backend_t;

bool nvme_backend_is_valid(const nvme_backend_t *backend);

#ifdef __cplusplus
}
#endif

#endif /* BHARATOS_NVME_BACKEND_H */
