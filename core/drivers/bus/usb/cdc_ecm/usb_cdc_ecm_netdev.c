// SPDX-License-Identifier: MIT
#include "usb_cdc_ecm_netdev.h"
#include <stddef.h>

static int ecm_netdev_init(netdev_t *dev)
{
    (void)dev;
    return 0;
}
static int ecm_netdev_open(netdev_t *dev)
{
    (void)dev;
    return 0;
}
static int ecm_netdev_close(netdev_t *dev)
{
    (void)dev;
    return 0;
}

int bh_usb_cdc_ecm_netdev_xmit(netdev_t *dev, netbuf_t *buf)
{
    if (dev == NULL || buf == NULL || buf->data == NULL) return -1;
    bh_usb_cdc_ecm_netdev_adapter_t *ad = (bh_usb_cdc_ecm_netdev_adapter_t *)dev->priv;
    if (ad == NULL || ad->device == NULL) return -1;
    uint64_t txn = 0;
    bh_usb_cdc_ecm_status_t st = bh_usb_cdc_ecm_device_send_frame(
        ad->device, (const uint8_t *)buf->data, buf->len, &txn);
    if (st != BH_USB_CDC_ECM_STATUS_OK && st != BH_USB_CDC_ECM_STATUS_IN_PROGRESS) {
        ad->device->tx_dropped++;
        return -1;
    }
    return 0;
}

bh_usb_cdc_ecm_status_t bh_usb_cdc_ecm_netdev_init(
    bh_usb_cdc_ecm_netdev_adapter_t *adapter,
    bh_usb_cdc_ecm_device_t *device,
    const char *name)
{
    if (adapter == NULL || device == NULL) return BH_USB_CDC_ECM_ERR_INVALID_ARG;
    /* zero */
    uint8_t *p = (uint8_t *)adapter;
    for (size_t i = 0; i < sizeof(*adapter); i++) p[i] = 0;
    adapter->device = device;
    adapter->netdev.priv = adapter;
    if (name) {
        size_t i = 0;
        for (; i < 15 && name[i] != 0; i++) adapter->name[i] = name[i];
        adapter->name[i] = 0;
        adapter->netdev.name = adapter->name;
    }
    for (size_t i = 0; i < MAC_ADDR_LEN; i++) adapter->netdev.mac[i] = device->mac[i];
    adapter->netdev.mtu = device->max_segment_size;
    adapter->netdev.init = ecm_netdev_init;
    adapter->netdev.open = ecm_netdev_open;
    adapter->netdev.close = ecm_netdev_close;
    adapter->netdev.xmit = bh_usb_cdc_ecm_netdev_xmit;
    return BH_USB_CDC_ECM_STATUS_OK;
}
