/* SPDX-License-Identifier: MIT */
#include "nvme_sim_backend.h"

static uint64_t sim_now_ns(void *ctx)
{
    const nvme_sim_controller_t *sim = (const nvme_sim_controller_t *)ctx;
    return sim->now_ns;
}

static nvme_queue_result_t sim_prepare_dma(void *ctx, uint64_t dma_address,
                                           void *cpu_address, size_t length)
{
    if (length > UINT32_MAX) {
        return NVME_QUEUE_ERR_INVALID_ARGUMENT;
    }
    return nvme_sim_add_dma_region((nvme_sim_controller_t *)ctx, dma_address,
                                   cpu_address, (uint32_t)length);
}

static nvme_queue_result_t sim_progress(void *ctx)
{
    nvme_sim_controller_t *sim = (nvme_sim_controller_t *)ctx;
    nvme_queue_result_t result = nvme_sim_advance(sim, 1000000U);
    if (result != NVME_QUEUE_OK) {
        return result;
    }
    return nvme_sim_process(sim);
}

static nvme_queue_result_t sim_sync_for_device(void *ctx, size_t length)
{
    (void)ctx;
    (void)length;
    return NVME_QUEUE_OK;
}

static nvme_queue_result_t sim_sync_for_cpu(void *ctx, size_t length)
{
    (void)ctx;
    (void)length;
    return NVME_QUEUE_OK;
}

static nvme_queue_result_t sim_reset(void *ctx)
{
    nvme_sim_controller_t *sim = (nvme_sim_controller_t *)ctx;
    nvme_queue_result_t result = nvme_sim_reset(sim);
    if (result != NVME_QUEUE_OK) {
        return result;
    }
    for (uint32_t i = 0U; i < NVME_SIM_MAX_QUEUES; ++i) {
        nvme_queue_t *queue = sim->queues[i];
        if (queue != NULL &&
            nvme_queue_get_state(queue) == NVME_QUEUE_STATE_QUIESCED) {
            result = nvme_queue_reset_cleanup(queue);
            if (result != NVME_QUEUE_OK) {
                return result;
            }
        }
    }
    return nvme_sim_reset_complete(sim);
}

static nvme_queue_result_t sim_remove(void *ctx)
{
    return nvme_sim_remove((nvme_sim_controller_t *)ctx);
}

static const nvme_backend_ops_t sim_ops = {
    .now_ns = sim_now_ns,
    .prepare_dma = sim_prepare_dma,
    .progress = sim_progress,
    .sync_for_device = sim_sync_for_device,
    .sync_for_cpu = sim_sync_for_cpu,
    .reset = sim_reset,
    .remove = sim_remove,
};

nvme_queue_result_t nvme_sim_backend_bind(nvme_backend_t *backend,
                                          nvme_sim_controller_t *sim)
{
    if (backend == NULL || sim == NULL || !nvme_sim_is_ready(sim)) {
        return NVME_QUEUE_ERR_INVALID_ARGUMENT;
    }
    backend->ops = &sim_ops;
    backend->ctx = sim;
    return NVME_QUEUE_OK;
}
