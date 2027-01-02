// SPDX-License-Identifier: MIT
#ifndef BHARAT_DRIVER_USB_CDC_ECM_NETDEV_H
#define BHARAT_DRIVER_USB_CDC_ECM_NETDEV_H

#include "usb_cdc_ecm.h"
#include "net/netdev.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    netdev_t netdev;
    bh_usb_cdc_ecm_device_t *device;
    char name[16];
} bh_usb_cdc_ecm_netdev_adapter_t;

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_netdev_init(
    bh_usb_cdc_ecm_netdev_adapter_t *adapter,
    bh_usb_cdc_ecm_device_t *device,
    const char *name);

int bh_usb_cdc_ecm_netdev_xmit(netdev_t *dev, netbuf_t *buf);

#ifdef __cplusplus
}
#endif

#endif /* BHARAT_DRIVER_USB_CDC_ECM_NETDEV_H */
