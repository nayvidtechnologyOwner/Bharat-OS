/* SPDX-License-Identifier: MIT */
#include "nvme_backend.h"

bool nvme_backend_is_valid(const nvme_backend_t *backend)
{
    return backend != NULL && backend->ops != NULL && backend->ctx != NULL &&
           backend->ops->now_ns != NULL &&
           backend->ops->prepare_dma != NULL &&
           backend->ops->progress != NULL &&
           backend->ops->sync_for_device != NULL &&
           backend->ops->sync_for_cpu != NULL &&
           backend->ops->reset != NULL &&
           backend->ops->remove != NULL;
}
