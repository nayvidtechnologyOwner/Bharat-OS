/* SPDX-License-Identifier: MIT */
#ifndef BHARATOS_NVME_SIM_BACKEND_H
#define BHARATOS_NVME_SIM_BACKEND_H

#include "nvme_backend.h"
#include "nvme_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

nvme_queue_result_t nvme_sim_backend_bind(nvme_backend_t *backend,
                                          nvme_sim_controller_t *sim);

#ifdef __cplusplus
}
#endif

#endif /* BHARATOS_NVME_SIM_BACKEND_H */
