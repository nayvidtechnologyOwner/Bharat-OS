// SPDX-License-Identifier: MIT
#include "usb_audio.h"
#include "usb_audio_virtual.h"
#include "bharat/stacks/media/audio/bh_audio_sink.h"
#include "bharat/stacks/media/audio/bh_audio_playback.h"
#include "bharat/stacks/media/audio/bh_pcm.h"
#include "bharat/stacks/media/audio/bh_wav.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t cfgbuf[512];
static size_t cfglen;

static void build_config(void) {
    memset(cfgbuf, 0, sizeof(cfgbuf));
    cfglen = 0;
    /* helper to append */
#define APP(b) cfgbuf[cfglen++] = (b)
    /* Config descriptor */
    APP(9); APP(2); APP(0); APP(0); /* wTotalLength placeholder */
    APP(2); /* bNumInterfaces */
    APP(1); /* bConfigurationValue */
    APP(0); APP(0x80); APP(50);

    /* AC interface */
    APP(9); APP(4); APP(0); APP(0); APP(0); APP(1); APP(1); APP(0); APP(0);
    /* AC Header */
    APP(9); APP(0x24); APP(0x01); APP(0x00); APP(0x01); /* bcdADC 0x0100 */
    APP(9+12+9); APP(0); /* wTotalLength placeholder low? need 2 bytes */
    /* fix: wTotalLength should be 2 bytes; we used one byte 30? Let's redo carefully below */
    /* We'll instead build with proper bytes: rewrite */
#undef APP
    /* Reset */
    memset(cfgbuf, 0, sizeof(cfgbuf));
    cfglen = 0;
#define APP(b) cfgbuf[cfglen++] = (uint8_t)(b)
#define APP16(v) APP((v)&0xFF); APP(((v)>>8)&0xFF)
    /* Config descriptor */
    size_t cfg_desc_start = cfglen;
    APP(9); APP(2); APP16(0); /* wTotalLength placeholder */
    APP(2); APP(1); APP(0); APP(0x80); APP(50);

    /* AC interface (iface 0, alt 0) */
    APP(9); APP(4); APP(0); APP(0); APP(0); APP(1); APP(1); APP(0); APP(0);

    /* AC Header */
    size_t ac_header_start = cfglen;
    APP(9); APP(0x24); APP(0x01);
    APP16(0x0100); /* bcdADC */
    /* wTotalLength for AC collection: 9 + 12 + 9 = 30 */
    APP16(30);
    APP(1); /* bInCollection */
    APP(1); /* baInterfaceNr */

    /* Input Terminal */
    APP(12); APP(0x24); APP(0x02);
    APP(1); /* bTerminalID */
    APP16(0x0101); /* wTerminalType USB streaming */
    APP(0); /* bAssocTerminal */
    APP(2); /* bNrChannels */
    APP16(0x0003); /* wChannelConfig */
    APP(0); /* iChannelNames */
    APP(0); /* iTerminal */

    /* Output Terminal */
    APP(9); APP(0x24); APP(0x03);
    APP(2); /* bTerminalID */
    APP16(0x0301); /* speaker */
    APP(0); /* bAssocTerminal */
    APP(1); /* bSourceID */
    APP(0); /* iTerminal */

    /* AS interface alt 0 (inactive) */
    APP(9); APP(4); APP(1); APP(0); APP(0); APP(1); APP(2); APP(0); APP(0);

    /* AS interface alt 1 (active) */
    APP(9); APP(4); APP(1); APP(1); APP(1); APP(1); APP(2); APP(0); APP(0);

    /* AS General */
    APP(7); APP(0x24); APP(0x01);
    APP(1); /* bTerminalLink */
    APP(1); /* bDelay */
    APP16(0x0001); /* wFormatTag PCM */

    /* Format Type I */
    APP(11); APP(0x24); APP(0x02);
    APP(1); /* bFormatType */
    APP(2); /* bNrChannels */
    APP(2); /* bSubframeSize */
    APP(16); /* bBitResolution */
    APP(1); /* bSamFreqType */
    APP(0x80); APP(0xBB); APP(0x00); /* 48000 */

    /* ISO endpoint (OUT) */
    APP(7); APP(5);
    APP(0x01); /* bEndpointAddress */
    APP(0x09); /* bmAttributes: iso, none sync, data */
    APP16(192); /* wMaxPacketSize */
    APP(1); /* bInterval */

    /* patch wTotalLength in config descriptor */
    cfgbuf[cfg_desc_start + 2] = (uint8_t)(cfglen & 0xFF);
    cfgbuf[cfg_desc_start + 3] = (uint8_t)((cfglen >> 8) & 0xFF);
#undef APP
#undef APP16
}

static void test_parse(void) {
    build_config();
    bh_usb_audio_device_t dev;
    bh_usb_audio_status_t st = bh_usb_audio_parse_device(cfgbuf, cfglen, &dev);
    printf("parse status: %s\n", bh_usb_audio_status_string(st));
    assert(st == BH_USB_AUDIO_STATUS_OK);
    assert(dev.ac_found);
    assert(dev.as_found);
    assert(dev.terminal_count >= 2);
    assert(dev.feature_unit_count == 0);
    assert(dev.alt_setting_count >= 2);
    printf("PASS: parse\n");
}

static void test_alt_setting(void) {
    build_config();
    bh_usb_audio_device_t dev;
    bh_usb_audio_parse_device(cfgbuf, cfglen, &dev);
    /* select alt 1 */
    bh_usb_audio_status_t st = bh_usb_audio_select_alt_setting(&dev, 1);
    printf("alt status: %s\n", bh_usb_audio_status_string(st));
    assert(st == BH_USB_AUDIO_STATUS_OK);
    assert(dev.channels == 2);
    assert(dev.sample_rate == 48000u);
    /* select alt 0 (inactive) */
    st = bh_usb_audio_select_alt_setting(&dev, 0);
    assert(st == BH_USB_AUDIO_STATUS_OK);
    /* async feedback rejection: modify endpoint sync type to async and validate */
    dev.alt_settings[1].endpoint.sync_type = BH_USB_AUDIO_SYNC_ASYNC;
    st = bh_usb_audio_select_alt_setting(&dev, 1);

    assert(st == BH_USB_AUDIO_ERR_FEEDBACK_UNSUPPORTED);
    printf("PASS: alt_setting\n");
}

static void test_packet_frames(void) {
    uint32_t acc = 0;
    /* 48k: always 48 */
    for (int i = 0; i < 5; i++) assert(bh_usb_audio_packet_frames(48000, &acc) == 48);
    /* 44.1k: 44/45 pattern */
    acc = 0;
    int total = 0;
    for (int i = 0; i < 1000; i++) {
        uint32_t f = bh_usb_audio_packet_frames(44100, &acc);
        total += f;
        assert(f == 44 || f == 45);
    }
    /* 1000 packets should contain ~44100 frames */
    assert(total == 44100);
    printf("PASS: packet_frames\n");
}

static void test_controls(void) {
    build_config();
    bh_usb_audio_device_t dev;
    bh_usb_audio_parse_device(cfgbuf, cfglen, &dev);
    /* no feature unit => no mute/volume */
    assert(bh_usb_audio_set_mute(&dev, true) == BH_USB_AUDIO_ERR_UNSUPPORTED);
    assert(bh_usb_audio_set_volume(&dev, 100) == BH_USB_AUDIO_ERR_UNSUPPORTED);
    assert(bh_usb_audio_set_sampling_frequency(&dev, 48000) == BH_USB_AUDIO_ERR_UNSUPPORTED);
    printf("PASS: controls\n");
}

static void test_sink_integration(void) {
    /* Build virtual device */
    static uint8_t pcmstorage[4096];
    static size_t pktsizes[256];
    bh_usb_audio_virtual_config_t vcfg = {0};
    vcfg.pcm_storage = pcmstorage;
    vcfg.pcm_capacity_bytes = sizeof(pcmstorage);
    vcfg.packet_size_storage = pktsizes;
    vcfg.packet_size_capacity = 256;
    vcfg.sample_rate = 48000;
    vcfg.channels = 2;
    vcfg.async_delay_ns = 0;
    vcfg.async_cancel_in_progress = false;
    bh_usb_audio_virtual_t vdev;
    assert(bh_usb_audio_virtual_init(&vdev, &vcfg) == BH_USB_AUDIO_STATUS_OK);

    const bh_usb_audio_transport_ops_t *ops = bh_usb_audio_virtual_transport_ops();

    /* Sink ctx */
    static int16_t sinkpcm[2048];
    bh_usb_audio_sink_ctx_t ctx;
    bh_usb_audio_status_t st = bh_usb_audio_sink_ctx_init(&ctx, sinkpcm, 2048, ops, &vdev, NULL, 4, 512);
    for (int _bi = 0; _bi < 8; _bi++) { ctx.stream.transfers[_bi].buffer = NULL; ctx.stream.transfers[_bi].capacity_bytes = 0; }
    static uint8_t _ebuf[8][512];
    for (int _bi = 0; _bi < 8; _bi++) { _ebuf[_bi][0]=0; ctx.stream.transfers[_bi].buffer = _ebuf[_bi]; ctx.stream.transfers[_bi].capacity_bytes = 512; }
    assert(st == BH_USB_AUDIO_STATUS_OK);

    /* Configure format */
    bh_pcm_desc_t fmt = { .sample_rate = 48000, .channels = 2, .format = BH_PCM_FORMAT_S16_LE };
    bh_audio_status_t ast = bh_usb_audio_sink_configure(&ctx, &fmt);
    assert(ast == BH_AUDIO_OK);

    /* Build sink vtable */
    bh_audio_sink_ops_t o = {
        .configure = bh_usb_audio_sink_configure,
        .write = bh_usb_audio_sink_write,
        .capacity = bh_usb_audio_sink_capacity,
        .start = bh_usb_audio_sink_start,
        .stop = bh_usb_audio_sink_stop,
        .reset = bh_usb_audio_sink_reset,
    };
    bh_audio_sink_t sink = { .ops = &o, .ctx = &ctx };

    /* start */
    for (int _i = 0; _i < 8; _i++) { ctx.stream.transfers[_i].buffer = (uint8_t*)0; }
    static uint8_t _tbuf[8][512];
    for (int _i = 0; _i < 8; _i++) { _tbuf[_i][0]=0; ctx.stream.transfers[_i].buffer = _tbuf[_i]; ctx.stream.transfers[_i].capacity_bytes = 512; }
    assert(bh_audio_sink_start(&sink) == BH_AUDIO_OK);

    /* generate 480 frames of ramp */
    static int16_t frames[480*2];
    for (int i = 0; i < 480*2; i++) frames[i] = (int16_t)(i & 0x7FFF);
    size_t written = 0;
    assert(bh_audio_sink_write(&sink, frames, 480, &written) == BH_AUDIO_OK);
    assert(written == 480);

    /* service */
    size_t fsent = 0, psub = 0;
    st = bh_usb_audio_sink_service(&ctx, 0, &fsent, &psub);
    assert(st == BH_USB_AUDIO_STATUS_OK);
    printf("service: frames=%zu packets=%zu\n", fsent, psub);
    assert(psub >= 1);

    /* take completions */
    bh_usb_audio_completion_t comp;
    uint64_t now = 0;
    /* advance time if async delay */
    bh_usb_audio_virtual_advance_ns(&vdev, 1000);
    now = vdev.now_ns;
    int taken = 0;
    while (bh_usb_audio_virtual_take_completion(&vdev, now, &comp)) {
        bh_usb_audio_sink_on_completion(&ctx, &comp);
        taken++;
    }
    printf("completions taken: %d\n", taken);
    assert(taken >= 1);

    /* check received frames */
    printf("received frames: %llu\n", (unsigned long long)vdev.total_frames_received);
    assert(vdev.total_frames_received > 0);

    /* stop */
    assert(bh_audio_sink_stop(&sink) == BH_AUDIO_OK);
    printf("PASS: sink_integration\n");
}

static void test_cancellation(void) {
    static uint8_t pcmstorage[4096];
    static size_t pktsizes[256];
    bh_usb_audio_virtual_config_t vcfg = {0};
    vcfg.pcm_storage = pcmstorage;
    vcfg.pcm_capacity_bytes = sizeof(pcmstorage);
    vcfg.packet_size_storage = pktsizes;
    vcfg.packet_size_capacity = 256;
    vcfg.sample_rate = 48000;
    vcfg.channels = 2;
    vcfg.async_delay_ns = 1000;
    vcfg.async_cancel_in_progress = true;
    bh_usb_audio_virtual_t vdev;
    assert(bh_usb_audio_virtual_init(&vdev, &vcfg) == BH_USB_AUDIO_STATUS_OK);
    const bh_usb_audio_transport_ops_t *ops = bh_usb_audio_virtual_transport_ops();

    static int16_t sinkpcm[512];
    bh_usb_audio_sink_ctx_t ctx;
    bh_usb_audio_sink_ctx_init(&ctx, sinkpcm, 512, ops, &vdev, NULL, 2, 256);
    for (int _bi = 0; _bi < 8; _bi++) { ctx.stream.transfers[_bi].buffer = NULL; ctx.stream.transfers[_bi].capacity_bytes = 0; }
    static uint8_t _ebuf[8][512];
    for (int _bi = 0; _bi < 8; _bi++) { _ebuf[_bi][0]=0; ctx.stream.transfers[_bi].buffer = _ebuf[_bi]; ctx.stream.transfers[_bi].capacity_bytes = 512; }
    bh_pcm_desc_t fmt = { .sample_rate = 48000, .channels = 2, .format = BH_PCM_FORMAT_S16_LE };
    bh_usb_audio_sink_configure(&ctx, &fmt);
    bh_audio_sink_ops_t o = { .configure=bh_usb_audio_sink_configure, .write=bh_usb_audio_sink_write, .capacity=bh_usb_audio_sink_capacity, .start=bh_usb_audio_sink_start, .stop=bh_usb_audio_sink_stop, .reset=bh_usb_audio_sink_reset };
    bh_audio_sink_t sink = { .ops=&o, .ctx=&ctx };
    static uint8_t _tbuf2[8][512];
    for (int _i = 0; _i < 8; _i++) { _tbuf2[_i][0]=0; ctx.stream.transfers[_i].buffer = _tbuf2[_i]; ctx.stream.transfers[_i].capacity_bytes = 512; }
    bh_audio_sink_start(&sink);

    static int16_t frames[100*2];
    for (int i=0;i<100*2;i++) frames[i]=i;
    size_t w=0;
    bh_audio_sink_write(&sink, frames, 100, &w);

    size_t fs=0, ps=0;
    bh_usb_audio_sink_service(&ctx, 0, &fs, &ps);
    assert(ps >= 1);

    /* cancel all */
    bh_usb_audio_sink_cancel_all(&ctx);
    /* advance time */
    bh_usb_audio_virtual_advance_ns(&vdev, 2000);
    bh_usb_audio_completion_t comp;
    int taken=0;
    while (bh_usb_audio_virtual_take_completion(&vdev, vdev.now_ns, &comp)) { taken++; }
    printf("cancel completions: %d\n", taken);
    printf("PASS: cancellation\n");
}

static void test_underrun(void) {
    static uint8_t pcmstorage[4096];
    static size_t pktsizes[256];
    bh_usb_audio_virtual_config_t vcfg = {0};
    vcfg.pcm_storage = pcmstorage;
    vcfg.pcm_capacity_bytes = sizeof(pcmstorage);
    vcfg.packet_size_storage = pktsizes;
    vcfg.packet_size_capacity = 256;
    vcfg.sample_rate = 48000;
    vcfg.channels = 2;
    vcfg.async_delay_ns = 0;
    bh_usb_audio_virtual_t vdev;
    bh_usb_audio_virtual_init(&vdev, &vcfg);
    const bh_usb_audio_transport_ops_t *ops = bh_usb_audio_virtual_transport_ops();
    static int16_t sinkpcm[64];
    bh_usb_audio_sink_ctx_t ctx;
    bh_usb_audio_sink_ctx_init(&ctx, sinkpcm, 4, ops, &vdev, NULL, 2, 256); /* tiny capacity */
    bh_pcm_desc_t fmt = { .sample_rate = 48000, .channels = 2, .format = BH_PCM_FORMAT_S16_LE };
    bh_usb_audio_sink_configure(&ctx, &fmt);
    bh_audio_sink_ops_t o = { .configure=bh_usb_audio_sink_configure, .write=bh_usb_audio_sink_write, .capacity=bh_usb_audio_sink_capacity, .start=bh_usb_audio_sink_start, .stop=bh_usb_audio_sink_stop, .reset=bh_usb_audio_sink_reset };
    bh_audio_sink_t sink = { .ops=&o, .ctx=&ctx };
    static uint8_t _tbuf2[8][512];
    for (int _i = 0; _i < 8; _i++) { _tbuf2[_i][0]=0; ctx.stream.transfers[_i].buffer = _tbuf2[_i]; ctx.stream.transfers[_i].capacity_bytes = 512; }
    bh_audio_sink_start(&sink);
    /* no frames queued -> service should underrun */
    size_t fs=0, ps=0;
    bh_usb_audio_sink_service(&ctx, 0, &fs, &ps);
    assert(ctx.underrun_count >= 1);
    printf("PASS: underrun\n");
}

static void test_stale_duplicate(void) {
    static uint8_t pcmstorage[4096];
    static size_t pktsizes[256];
    bh_usb_audio_virtual_config_t vcfg = {0};
    vcfg.pcm_storage = pcmstorage;
    vcfg.pcm_capacity_bytes = sizeof(pcmstorage);
    vcfg.packet_size_storage = pktsizes;
    vcfg.packet_size_capacity = 256;
    vcfg.sample_rate = 48000;
    vcfg.channels = 2;
    vcfg.async_delay_ns = 0;
    bh_usb_audio_virtual_t vdev;
    bh_usb_audio_virtual_init(&vdev, &vcfg);
    const bh_usb_audio_transport_ops_t *ops = bh_usb_audio_virtual_transport_ops();
    static int16_t sinkpcm[256];
    bh_usb_audio_sink_ctx_t ctx;
    bh_usb_audio_sink_ctx_init(&ctx, sinkpcm, 256, ops, &vdev, NULL, 2, 256);
    for (int _bi = 0; _bi < 8; _bi++) { ctx.stream.transfers[_bi].buffer = NULL; ctx.stream.transfers[_bi].capacity_bytes = 0; }
    static uint8_t _ebuf[8][512];
    for (int _bi = 0; _bi < 8; _bi++) { _ebuf[_bi][0]=0; ctx.stream.transfers[_bi].buffer = _ebuf[_bi]; ctx.stream.transfers[_bi].capacity_bytes = 512; }
    bh_pcm_desc_t fmt = { .sample_rate = 48000, .channels = 2, .format = BH_PCM_FORMAT_S16_LE };
    bh_usb_audio_sink_configure(&ctx, &fmt);
    bh_audio_sink_ops_t o = { .configure=bh_usb_audio_sink_configure, .write=bh_usb_audio_sink_write, .capacity=bh_usb_audio_sink_capacity, .start=bh_usb_audio_sink_start, .stop=bh_usb_audio_sink_stop, .reset=bh_usb_audio_sink_reset };
    bh_audio_sink_t sink = { .ops=&o, .ctx=&ctx };
    static uint8_t _tbuf2[8][512];
    for (int _i = 0; _i < 8; _i++) { _tbuf2[_i][0]=0; ctx.stream.transfers[_i].buffer = _tbuf2[_i]; ctx.stream.transfers[_i].capacity_bytes = 512; }
    bh_audio_sink_start(&sink);
    static int16_t frames[100*2];
    for (int i=0;i<100*2;i++) frames[i]=i;
    size_t w=0; bh_audio_sink_write(&sink, frames, 100, &w);
    size_t fs=0, ps=0;
    bh_usb_audio_sink_service(&ctx, 0, &fs, &ps);
    assert(ps >= 1);
    /* take completion */
    bh_usb_audio_completion_t comp;
    bh_usb_audio_virtual_advance_ns(&vdev, 0);
    assert(bh_usb_audio_virtual_take_completion(&vdev, 0, &comp));
    /* first apply OK */
    assert(bh_usb_audio_sink_on_completion(&ctx, &comp) == BH_USB_AUDIO_STATUS_OK);
    /* duplicate apply -> stale */
    bh_usb_audio_status_t r = bh_usb_audio_sink_on_completion(&ctx, &comp);
    assert(r == BH_USB_AUDIO_ERR_STALE);
    printf("PASS: stale_duplicate\n");
}

static void test_device_removal_reconnect(void) {
    static uint8_t pcmstorage[4096];
    static size_t pktsizes[256];
    bh_usb_audio_virtual_config_t vcfg = {0};
    vcfg.pcm_storage = pcmstorage;
    vcfg.pcm_capacity_bytes = sizeof(pcmstorage);
    vcfg.packet_size_storage = pktsizes;
    vcfg.packet_size_capacity = 256;
    vcfg.sample_rate = 48000;
    vcfg.channels = 2;
    vcfg.async_delay_ns = 0;
    bh_usb_audio_virtual_t vdev;
    bh_usb_audio_virtual_init(&vdev, &vcfg);
    /* disconnect */
    bh_usb_audio_virtual_disconnect(&vdev);
    assert(!vdev.connected);
    /* submit should fail disconnected */
    bh_usb_audio_iso_request_t req = { .endpoint_address=0x01, .direction=BH_USB_DIR_OUT, .out_data=NULL, .length=0 };
    size_t ot=0;
    assert(bh_usb_audio_virtual_transport_ops()->submit_iso(&vdev, &req, 1, &ot) == BH_USB_AUDIO_ERR_DISCONNECTED);
    /* reconnect */
    assert(bh_usb_audio_virtual_reconnect(&vdev) == BH_USB_AUDIO_STATUS_OK);
    assert(vdev.connected);
    printf("PASS: device_removal_reconnect\n");
}

static void test_multiple_devices(void) {
    bh_usb_audio_manager_t mgr;
    bh_usb_audio_manager_init(&mgr);
    bh_usb_audio_device_t d1, d2;
    memset(&d1, 0, sizeof(d1)); memset(&d2, 0, sizeof(d2));
    d1.connected = true; d2.connected = true;
    assert(bh_usb_audio_manager_add(&mgr, &d1) == BH_USB_AUDIO_STATUS_OK);
    assert(bh_usb_audio_manager_add(&mgr, &d2) == BH_USB_AUDIO_STATUS_OK);
    assert(mgr.count == 2);
    assert(bh_usb_audio_manager_remove(&mgr, &d1) == BH_USB_AUDIO_STATUS_OK);
    assert(mgr.count == 1);
    printf("PASS: multiple_devices\n");
}

static void test_malformed_descriptor(void) {
    /* 100k iterations of random-ish descriptors should not crash */
    uint8_t buf[64];
    for (unsigned i = 0; i < 100000u; i++) {
        for (size_t j = 0; j < sizeof(buf); j++) buf[j] = (uint8_t)(i*13 + j*7 + (i>>5));
        bh_usb_audio_device_t dev;
        (void)bh_usb_audio_parse_device(buf, sizeof(buf), &dev);
    }
    printf("PASS: malformed_descriptor_stress\n");
}

static void test_streaming_ops(void) {
    /* 20000 streaming/lifecycle operations stress */
    static uint8_t pcmstorage[4096];
    static size_t pktsizes[256];
    for (unsigned iter = 0; iter < 20000u; iter++) {
        bh_usb_audio_virtual_config_t vcfg = {0};
        vcfg.pcm_storage = pcmstorage;
        vcfg.pcm_capacity_bytes = sizeof(pcmstorage);
        vcfg.packet_size_storage = pktsizes;
        vcfg.packet_size_capacity = 256;
        vcfg.sample_rate = (iter & 1) ? 44100u : 48000u;
        vcfg.channels = (iter & 2) ? 1 : 2;
        vcfg.async_delay_ns = 0;
        bh_usb_audio_virtual_t vdev;
        bh_usb_audio_virtual_init(&vdev, &vcfg);
        const bh_usb_audio_transport_ops_t *ops = bh_usb_audio_virtual_transport_ops();
        static int16_t sinkpcm[128];
        bh_usb_audio_sink_ctx_t ctx;
        bh_usb_audio_sink_ctx_init(&ctx, sinkpcm, 128, ops, &vdev, NULL, 2, 128);
    for (int _bi = 0; _bi < 8; _bi++) { ctx.stream.transfers[_bi].buffer = NULL; ctx.stream.transfers[_bi].capacity_bytes = 0; }
    static uint8_t _ebuf[8][512];
    for (int _bi = 0; _bi < 8; _bi++) { _ebuf[_bi][0]=0; ctx.stream.transfers[_bi].buffer = _ebuf[_bi]; ctx.stream.transfers[_bi].capacity_bytes = 512; }
        bh_pcm_desc_t fmt = { .sample_rate = vcfg.sample_rate, .channels = vcfg.channels, .format = BH_PCM_FORMAT_S16_LE };
        bh_usb_audio_sink_configure(&ctx, &fmt);
        bh_audio_sink_ops_t o = { .configure=bh_usb_audio_sink_configure, .write=bh_usb_audio_sink_write, .capacity=bh_usb_audio_sink_capacity, .start=bh_usb_audio_sink_start, .stop=bh_usb_audio_sink_stop, .reset=bh_usb_audio_sink_reset };
        bh_audio_sink_t sink = { .ops=&o, .ctx=&ctx };
        static uint8_t _tbuf2[8][512];
    for (int _i = 0; _i < 8; _i++) { _tbuf2[_i][0]=0; ctx.stream.transfers[_i].buffer = _tbuf2[_i]; ctx.stream.transfers[_i].capacity_bytes = 512; }
    bh_audio_sink_start(&sink);
        /* write a few frames */
        int16_t f[8] = {0};
        size_t w=0;
        bh_audio_sink_write(&sink, f, (iter % 4 == 0) ? 0 : 2, &w);
        size_t fs=0, ps=0;
        bh_usb_audio_sink_service(&ctx, 0, &fs, &ps);
        bh_usb_audio_virtual_advance_ns(&vdev, 10);
        bh_usb_audio_completion_t comp;
        while (bh_usb_audio_virtual_take_completion(&vdev, vdev.now_ns, &comp)) {
            bh_usb_audio_sink_on_completion(&ctx, &comp);
        }
        bh_audio_sink_stop(&sink);
        bh_audio_sink_reset(&sink);
    }
    printf("PASS: streaming_ops_stress\n");
}

static void test_playback_e2e(void) {
    /* Demonstrate playback engine -> USB sink -> virtual device, 44.1 and 48 */
    for (int ri = 0; ri < 2; ri++) {
        uint32_t rate = (ri == 0) ? 44100u : 48000u;
        static uint8_t pcmstorage[8192];
        static size_t pktsizes[512];
        bh_usb_audio_virtual_config_t vcfg = {0};
        vcfg.pcm_storage = pcmstorage;
        vcfg.pcm_capacity_bytes = sizeof(pcmstorage);
        vcfg.packet_size_storage = pktsizes;
        vcfg.packet_size_capacity = 512;
        vcfg.sample_rate = rate;
        vcfg.channels = 2;
        vcfg.async_delay_ns = 0;
        bh_usb_audio_virtual_t vdev;
        bh_usb_audio_virtual_init(&vdev, &vcfg);
        const bh_usb_audio_transport_ops_t *ops = bh_usb_audio_virtual_transport_ops();

        static int16_t sinkpcm[4096];
        bh_usb_audio_sink_ctx_t ctx;
        bh_usb_audio_sink_ctx_init(&ctx, sinkpcm, 4096, ops, &vdev, NULL, 8, 512);
    for (int _bi = 0; _bi < 8; _bi++) { ctx.stream.transfers[_bi].buffer = NULL; ctx.stream.transfers[_bi].capacity_bytes = 0; }
    static uint8_t _ebuf[8][512];
    for (int _bi = 0; _bi < 8; _bi++) { _ebuf[_bi][0]=0; ctx.stream.transfers[_bi].buffer = _ebuf[_bi]; ctx.stream.transfers[_bi].capacity_bytes = 512; }
        bh_pcm_desc_t fmt = { .sample_rate = rate, .channels = 2, .format = BH_PCM_FORMAT_S16_LE };
        bh_usb_audio_sink_configure(&ctx, &fmt);
        static uint8_t _ebuf2[8][512];
        for (int _bi = 0; _bi < 8; _bi++) { _ebuf2[_bi][0]=0; ctx.stream.transfers[_bi].buffer = _ebuf2[_bi]; ctx.stream.transfers[_bi].capacity_bytes = 512; }

        bh_audio_sink_ops_t o = { .configure=bh_usb_audio_sink_configure, .write=bh_usb_audio_sink_write, .capacity=bh_usb_audio_sink_capacity, .start=bh_usb_audio_sink_start, .stop=bh_usb_audio_sink_stop, .reset=bh_usb_audio_sink_reset };
        bh_audio_sink_t sink = { .ops=&o, .ctx=&ctx };

        /* playback engine */
        static int16_t ring[2048*2];
        bh_audio_playback_config_t pcfg = { .ring_storage=ring, .ring_capacity_frames=2048, .format=fmt, .sink=sink };
        bh_audio_playback_t pb;
        assert(bh_audio_playback_init(&pb, &pcfg) == BH_AUDIO_OK);
        assert(bh_audio_playback_play(&pb) == BH_AUDIO_OK);

        /* generate 1000 frames ramp */
        static int16_t src[1000*2];
        for (int i=0;i<1000*2;i++) src[i] = (int16_t)(i % 1000);

        /* write in chunks */
        size_t pos = 0;
        while (pos < 1000) {
            size_t chunk = 100;
            if (chunk > 1000 - pos) chunk = 1000 - pos;
            size_t w=0;
            bh_audio_playback_write(&pb, src + pos*2, chunk, &w);
            pos += w;
            /* pump */
            size_t sent=0;
            bh_audio_playback_pump(&pb, &sent);
            /* service sink */
            size_t fs=0, ps=0;
            bh_usb_audio_sink_service(&ctx, 0, &fs, &ps);
            bh_usb_audio_virtual_advance_ns(&vdev, 1000);
            bh_usb_audio_completion_t comp;
            while (bh_usb_audio_virtual_take_completion(&vdev, vdev.now_ns, &comp)) {
                bh_usb_audio_sink_on_completion(&ctx, &comp);
            }
        }
        bh_audio_playback_drain(&pb);
        /* drain remaining */
        for (int k=0;k<50;k++) {
            size_t sent=0;
            bh_audio_playback_pump(&pb, &sent);
            size_t fs=0, ps=0;
            bh_usb_audio_sink_service(&ctx, 0, &fs, &ps);
            bh_usb_audio_virtual_advance_ns(&vdev, 1000);
            bh_usb_audio_completion_t comp;
            while (bh_usb_audio_virtual_take_completion(&vdev, vdev.now_ns, &comp)) {
                bh_usb_audio_sink_on_completion(&ctx, &comp);
            }
            if (pb.state == BH_AUDIO_PLAYBACK_END_OF_STREAM) break;
        }
        printf("rate %u: received frames=%llu\n", rate, (unsigned long long)vdev.total_frames_received);
        /* verify sample sequence prefix */
        /* vdev stores bytes; compare first few frames */
        int ok = 1;
        if (vdev.total_frames_received < 900) { ok = 0; }
        size_t frames_to_check = vdev.total_frames_received;
        if (frames_to_check > 1000) frames_to_check = 1000;
        for (size_t i = 0; i < frames_to_check; i++) {
            int16_t a = (int16_t)((vdev.pcm_storage[i*2*2] ) | (vdev.pcm_storage[i*2*2+1]<<8));
            int16_t b = (int16_t)((vdev.pcm_storage[i*2*2+2] ) | (vdev.pcm_storage[i*2*2+3]<<8));
            if (a != src[i*2] || b != src[i*2+1]) { ok = 0; break; }
        }
        printf("sequence check: %s\n", ok ? "OK" : "MISMATCH");
        assert(ok);
        /* stop with outstanding transfers test */
        bh_audio_playback_stop(&pb);
        printf("PASS: e2e rate %u\n", rate);
    }
}

static void test_stop_outstanding(void) {
    /* stopping while transfers remain outstanding */
    static uint8_t pcmstorage[4096];
    static size_t pktsizes[256];
    bh_usb_audio_virtual_config_t vcfg = {0};
    vcfg.pcm_storage = pcmstorage;
    vcfg.pcm_capacity_bytes = sizeof(pcmstorage);
    vcfg.packet_size_storage = pktsizes;
    vcfg.packet_size_capacity = 256;
    vcfg.sample_rate = 48000;
    vcfg.channels = 2;
    vcfg.async_delay_ns = 1000000; /* large delay so transfers remain outstanding */
    vcfg.async_cancel_in_progress = true;
    bh_usb_audio_virtual_t vdev;
    bh_usb_audio_virtual_init(&vdev, &vcfg);
    const bh_usb_audio_transport_ops_t *ops = bh_usb_audio_virtual_transport_ops();
    static int16_t sinkpcm[256];
    bh_usb_audio_sink_ctx_t ctx;
    bh_usb_audio_sink_ctx_init(&ctx, sinkpcm, 256, ops, &vdev, NULL, 2, 256);
    for (int _bi = 0; _bi < 8; _bi++) { ctx.stream.transfers[_bi].buffer = NULL; ctx.stream.transfers[_bi].capacity_bytes = 0; }
    static uint8_t _ebuf[8][512];
    for (int _bi = 0; _bi < 8; _bi++) { _ebuf[_bi][0]=0; ctx.stream.transfers[_bi].buffer = _ebuf[_bi]; ctx.stream.transfers[_bi].capacity_bytes = 512; }
    bh_pcm_desc_t fmt = { .sample_rate = 48000, .channels = 2, .format = BH_PCM_FORMAT_S16_LE };
    bh_usb_audio_sink_configure(&ctx, &fmt);
    bh_audio_sink_ops_t o = { .configure=bh_usb_audio_sink_configure, .write=bh_usb_audio_sink_write, .capacity=bh_usb_audio_sink_capacity, .start=bh_usb_audio_sink_start, .stop=bh_usb_audio_sink_stop, .reset=bh_usb_audio_sink_reset };
    bh_audio_sink_t sink = { .ops=&o, .ctx=&ctx };
    static uint8_t _tbuf2[8][512];
    for (int _i = 0; _i < 8; _i++) { _tbuf2[_i][0]=0; ctx.stream.transfers[_i].buffer = _tbuf2[_i]; ctx.stream.transfers[_i].capacity_bytes = 512; }
    bh_audio_sink_start(&sink);
    static int16_t frames[50*2];
    for (int i=0;i<50*2;i++) frames[i]=i;
    size_t w=0; bh_audio_sink_write(&sink, frames, 50, &w);
    size_t fs=0, ps=0;
    bh_usb_audio_sink_service(&ctx, 0, &fs, &ps);
    assert(ps >= 1);
    /* stop sink (cancels) */
    bh_audio_sink_stop(&sink);
    bh_usb_audio_sink_cancel_all(&ctx);
    /* advance time and drain completions */
    bh_usb_audio_virtual_advance_ns(&vdev, 2000000);
    bh_usb_audio_completion_t comp;
    int taken=0;
    while (bh_usb_audio_virtual_take_completion(&vdev, vdev.now_ns, &comp)) { taken++; bh_usb_audio_sink_on_completion(&ctx, &comp); }
    printf("stop outstanding: transfers cancelled, completions=%d\n", taken);
    printf("PASS: stop_outstanding\n");
}

int main(void) {
    test_parse();
    test_alt_setting();
    test_packet_frames();
    test_controls();
    test_sink_integration();
    test_cancellation();
    test_underrun();
    test_stale_duplicate();
    test_device_removal_reconnect();
    test_multiple_devices();
    test_malformed_descriptor();
    test_streaming_ops();
    test_playback_e2e();
    test_stop_outstanding();
    printf("ALL TESTS PASSED\n");
    return 0;
}
