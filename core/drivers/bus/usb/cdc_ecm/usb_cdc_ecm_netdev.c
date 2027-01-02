// SPDX-License-Identifier: MIT
#include "usb_cdc_ecm_netdev.h"
#include <stddef.h>

static int ecm_netdev_init(netdev_t *dev)
{
    if (dev == NULL) return -1;
    bh_usb_cdc_ecm_netdev_adapter_t *ad = (bh_usb_cdc_ecm_netdev_adapter_t *)dev->priv;
    if (ad == NULL || ad->device == NULL) return -1;
    if (!ad->device->connected) return -1;
    if (ad->device->mac_valid == false) {
        /* still allow, but mac may be unset */
    }
    dev->mtu = ad->device->max_segment_size > 14u ? ad->device->max_segment_size - 14u : ad->device->max_segment_size;
    if (dev->mtu == 0u) dev->mtu = 1500u;
    for (size_t i = 0u; i < MAC_ADDR_LEN; i++) dev->mac[i] = ad->device->mac[i];
    dev->flags = 0x01; /* UP */
    return 0;
}

static int ecm_netdev_open(netdev_t *dev)
{
    if (dev == NULL) return -1;
    bh_usb_cdc_ecm_netdev_adapter_t *ad = (bh_usb_cdc_ecm_netdev_adapter_t *)dev->priv;
    if (ad == NULL || ad->device == NULL) return -1;
    if (!ad->device->connected) return -1;
    dev->flags |= 0x01;
    if (ad->device->link_up) dev->flags |= 0x02;
    return 0;
}

static int ecm_netdev_close(netdev_t *dev)
{
    if (dev == NULL) return -1;
    bh_usb_cdc_ecm_netdev_adapter_t *ad = (bh_usb_cdc_ecm_netdev_adapter_t *)dev->priv;
    if (ad == NULL || ad->device == NULL) return -1;
    dev->flags &= (uint32_t)(~0x01u);
    return 0;
}

static void ecm_rx_callback(void *ctx, const uint8_t *data, size_t len)
{
    bh_usb_cdc_ecm_netdev_adapter_t *ad = (bh_usb_cdc_ecm_netdev_adapter_t *)ctx;
    if (ad == NULL || data == NULL || len == 0u) return;
    netbuf_t buf;
    /* zero */
    uint8_t *p = (uint8_t *)&buf;
    for (size_t i = 0u; i < sizeof(buf); i++) p[i] = 0u;
    buf.data = (void *)data;
    buf.len = (uint32_t)len;
    (void)netdev_receive(&ad->netdev, &buf);
}

int bh_usb_cdc_ecm_netdev_xmit(netdev_t *dev, netbuf_t *buf)
{
    if (dev == NULL || buf == NULL || buf->data == NULL) return -1;
    bh_usb_cdc_ecm_netdev_adapter_t *ad = (bh_usb_cdc_ecm_netdev_adapter_t *)dev->priv;
    if (ad == NULL || ad->device == NULL) return -1;
    if (!ad->device->connected) return -1;
    if (!ad->device->link_up) return -1;
    if (!(dev->flags & 0x01)) return -1;
    if (buf->len == 0u) return -1;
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
    uint8_t *p = (uint8_t *)adapter;
    for (size_t i = 0u; i < sizeof(*adapter); i++) p[i] = 0u;
    adapter->device = device;
    adapter->netdev.priv = adapter;
    if (name) {
        size_t i = 0u;
        for (; i < 15u && name[i] != 0; i++) adapter->name[i] = name[i];
        adapter->name[i] = 0u;
        adapter->netdev.name = adapter->name;
    }
    for (size_t i = 0u; i < MAC_ADDR_LEN; i++) adapter->netdev.mac[i] = device->mac[i];
    adapter->netdev.mtu = device->max_segment_size > 14u ? device->max_segment_size - 14u : device->max_segment_size;
    if (adapter->netdev.mtu == 0u) adapter->netdev.mtu = 1500u;
    adapter->netdev.init = ecm_netdev_init;
    adapter->netdev.open = ecm_netdev_open;
    adapter->netdev.close = ecm_netdev_close;
    adapter->netdev.xmit = bh_usb_cdc_ecm_netdev_xmit;
    /* register rx callback for delivery */
    (void)bh_usb_cdc_ecm_device_set_rx_callback(device, ecm_rx_callback, adapter);
    return BH_USB_CDC_ECM_STATUS_OK;
}

/* Implement netdev_receive if not provided elsewhere. */
int netdev_receive(netdev_t *dev, netbuf_t *buf)
{
    if (dev == NULL || buf == NULL) return -1;
    (void)dev; (void)buf;
    return 0;
}
