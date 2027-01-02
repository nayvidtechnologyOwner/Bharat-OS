// SPDX-License-Identifier: MIT
#include "usb_cdc_ecm.h"
#include "usb_cdc_ecm_virtual.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_status(void)
{
    assert(bh_usb_cdc_ecm_status_string(BH_USB_CDC_ECM_STATUS_OK) != NULL);
    printf("PASS: status_string\n");
}

static void test_mac_decode(void)
{
    /* Build a string descriptor for "001122334455" */
    uint8_t buf[2 + 12*2];
    buf[0] = sizeof(buf);
    buf[1] = 0x03;
    const char *hex = "001122334455";
    for (size_t i = 0; i < 12; i++) {
        buf[2 + i*2] = (uint8_t)hex[i];
        buf[2 + i*2 + 1] = 0;
    }
    uint8_t mac[6];
    assert(bh_usb_cdc_ecm_decode_mac_string(buf, sizeof(buf), mac) == BH_USB_CDC_ECM_STATUS_OK);
    assert(mac[0] == 0x00 && mac[1] == 0x11 && mac[2] == 0x22);
    assert(mac[3] == 0x33 && mac[4] == 0x44 && mac[5] == 0x55);
    /* invalid: all zero mac */
    uint8_t buf2[2 + 12*2];
    memcpy(buf2, buf, sizeof(buf2));
    for (size_t i = 0; i < 12; i++) buf2[2 + i*2] = '0';
    uint8_t mac2[6];
    assert(bh_usb_cdc_ecm_decode_mac_string(buf2, sizeof(buf2), mac2) == BH_USB_CDC_ECM_ERR_BAD_MAC);
    printf("PASS: mac_decode\n");
}

static void test_notifications(void)
{
    uint8_t buf[8];
    /* network connection connected */
    buf[0] = 0xA1; buf[1] = BH_USB_CDC_ECM_NOTIFY_NETWORK_CONNECTION;
    buf[2] = 0x01; buf[3] = 0x00; /* wValue=1 */
    buf[4] = 0x00; buf[5] = 0x00; /* wIndex=0 */
    buf[6] = 0x00; buf[7] = 0x00; /* wLength=0 */
    bool connected = false;
    assert(bh_usb_cdc_ecm_parse_network_connection_notification(buf, 8, 0, &connected) == BH_USB_CDC_ECM_STATUS_OK);
    assert(connected == true);

    /* connection speed */
    uint8_t buf2[16];
    memset(buf2, 0, 16);
    buf2[0] = 0xA1; buf2[1] = BH_USB_CDC_ECM_NOTIFY_CONNECTION_SPEED_CHANGE;
    buf2[6] = 0x08; /* wLength=8 */
    /* down/up at offset 8 */
    uint32_t down = 1000000u, up = 1000000u;
    buf2[8] = (uint8_t)(down); buf2[9]=(uint8_t)(down>>8); buf2[10]=(uint8_t)(down>>16); buf2[11]=(uint8_t)(down>>24);
    buf2[12] = (uint8_t)(up); buf2[13]=(uint8_t)(up>>8); buf2[14]=(uint8_t)(up>>16); buf2[15]=(uint8_t)(up>>24);
    uint32_t d, u;
    assert(bh_usb_cdc_ecm_parse_connection_speed_notification(buf2, 16, 0, &d, &u) == BH_USB_CDC_ECM_STATUS_OK);
    assert(d == down && u == up);
    printf("PASS: notifications\n");
}

static void test_ncm_ntb(void)
{
    /* Build an NTB with 2 datagrams. */
    const uint8_t f1[] = {1,2,3,4,5};
    const uint8_t f2[] = {6,7,8};
    const uint8_t *frames[] = {f1, f2};
    uint32_t lens[] = {5, 3};
    uint8_t buf[256];
    size_t out_len = 0;
    assert(bh_usb_cdc_ecm_build_ntb16(buf, sizeof(buf), 7, frames, lens, 2, 256, &out_len) == BH_USB_CDC_ECM_STATUS_OK);
    assert(out_len > 0);

    bh_usb_cdc_ecm_ntb_parse_result_t res;
    assert(bh_usb_cdc_ecm_parse_ntb16(buf, out_len, 256, &res) == BH_USB_CDC_ECM_STATUS_OK);
    assert(res.datagram_count == 2);
    /* verify contents */
    assert(res.datagrams[0].length == 5);
    assert(buf[res.datagrams[0].offset] == 1);
    assert(res.datagrams[1].length == 3);
    assert(buf[res.datagrams[1].offset] == 6);

    /* malformed: bad signature */
    uint8_t bad[256];
    memcpy(bad, buf, out_len);
    bad[0] = 0x00;
    bh_usb_cdc_ecm_ntb_parse_result_t res2;
    assert(bh_usb_cdc_ecm_parse_ntb16(bad, out_len, 256, &res2) != BH_USB_CDC_ECM_STATUS_OK);

    /* overlap detection: craft by tampering offset? skip */

    /* out of bounds datagram offset */
    uint8_t bad2[256];
    memcpy(bad2, buf, out_len);
    /* change first datagram index in NDP to exceed block */
    /* NDP at offset 12, entries start at 20; set index to 0xFFFF */
    bad2[20] = 0xFF; bad2[21] = 0xFF;
    bh_usb_cdc_ecm_ntb_parse_result_t res3;
    assert(bh_usb_cdc_ecm_parse_ntb16(bad2, out_len, 256, &res3) != BH_USB_CDC_ECM_STATUS_OK);

    /* Stress: 100k malformed NTB iterations. */
    uint8_t fuzz[128];
    for (unsigned i = 0; i < 100000u; i++) {
        for (size_t j = 0; j < sizeof(fuzz); j++) fuzz[j] = (uint8_t)(i * 31 + j * 17 + (i >> 3));
        bh_usb_cdc_ecm_ntb_parse_result_t rf;
        (void)bh_usb_cdc_ecm_parse_ntb16(fuzz, sizeof(fuzz), 256, &rf);
    }
    printf("PASS: ncm_ntb\n");
}

static void test_device_virtual(void)
{
    uint8_t io[512];
    bh_usb_cdc_ecm_virtual_config_t vcfg = {0};
    vcfg.io_buf = io;
    vcfg.io_cap = sizeof(io);
    vcfg.async_delay_ns = 0;
    bh_usb_cdc_ecm_virtual_t vdev;
    assert(bh_usb_cdc_ecm_virtual_init(&vdev, &vcfg) == BH_USB_CDC_ECM_STATUS_OK);

    uint8_t txbuf[64], rxbuf[64];
    bh_usb_cdc_ecm_device_config_t cfg = {0};
    cfg.comm_iface = 0; cfg.data_iface = 1;
    /* bulk endpoints */
    cfg.bulk_in.bEndpointAddress = 0x81;
    cfg.bulk_in.endpoint_number = 1;
    cfg.bulk_in.is_in = true;
    cfg.bulk_in.transfer_type = BH_USB_TRANSFER_BULK;
    cfg.bulk_in.max_packet_size = 64;
    cfg.bulk_in.bInterval = 0;
    cfg.bulk_out.bEndpointAddress = 0x02;
    cfg.bulk_out.endpoint_number = 2;
    cfg.bulk_out.transfer_type = BH_USB_TRANSFER_BULK;
    cfg.bulk_out.max_packet_size = 64;
    cfg.bulk_out.bInterval = 0;
    cfg.tx_stage = txbuf; cfg.tx_stage_cap = sizeof(txbuf);
    cfg.rx_stage = rxbuf; cfg.rx_stage_cap = sizeof(rxbuf);
    cfg.timeout_ns = 1000;
    cfg.max_segment_size = 1500;

    bh_usb_cdc_ecm_device_t dev;
    const bh_usb_cdc_ecm_transport_ops_t *ops = bh_usb_cdc_ecm_virtual_transport_ops();
    assert(bh_usb_cdc_ecm_device_init(&dev, &cfg, ops, &vdev) == BH_USB_CDC_ECM_STATUS_OK);

    bh_usb_cdc_ecm_device_connect(&dev);
    assert(dev.connected == true);
    /* set mac */
    uint8_t mac[6] = {0x00,0x11,0x22,0x33,0x44,0x55};
    assert(bh_usb_cdc_ecm_device_set_mac(&dev, mac) == BH_USB_CDC_ECM_STATUS_OK);

    /* send frame */
    uint8_t frame[] = {0xAA,0xBB,0xCC};
    uint64_t txn;
    assert(bh_usb_cdc_ecm_device_send_frame(&dev, frame, sizeof(frame), &txn) == BH_USB_CDC_ECM_STATUS_OK);

    /* rx request */
    uint64_t rtxn;
    assert(bh_usb_cdc_ecm_device_rx_request(&dev, 64, &rtxn) == BH_USB_CDC_ECM_STATUS_OK);

    /* disconnect */
    bh_usb_cdc_ecm_device_disconnect(&dev);
    assert(dev.connected == false);
    printf("PASS: device_virtual\n");
}

static void test_ntb_params(void)
{
    uint8_t buf[32];
    bh_usb_cdc_ecm_ncm_ntb_params_t p = {0};
    p.dw_ntb_in_max_size = 8192;
    p.dw_ntb_out_max_size = 8192;
    p.w_ndp_in_divisor = 4;
    p.w_ndp_in_payload_remainder = 0;
    p.w_ndp_in_alignment = 4;
    assert(bh_usb_cdc_ecm_ncm_ntb_params_encode(&p, buf, 28) == BH_USB_CDC_ECM_STATUS_OK);
    bh_usb_cdc_ecm_ncm_ntb_params_t q;
    assert(bh_usb_cdc_ecm_ncm_ntb_params_decode(buf, 28, &q) == BH_USB_CDC_ECM_STATUS_OK);
    assert(q.dw_ntb_in_max_size == 8192);
    printf("PASS: ntb_params\n");
}

int main(void)
{
    test_status();
    test_mac_decode();
    test_notifications();
    test_ncm_ntb();
    test_ntb_params();
    test_device_virtual();
    printf("ALL TESTS PASSED\n");
    return 0;
}
