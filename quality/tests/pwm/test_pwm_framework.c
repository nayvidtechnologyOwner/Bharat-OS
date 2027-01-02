/*
 * Host tests for BH-PWM-P1-001A.
 * Deterministic production PWM controller, ownership, configuration, pinctrl
 * integration and virtual backend tests. Uses only public production interfaces.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "../../../core/drivers/bus/gpio/pwm_core.h"
#include "../../../core/drivers/bus/gpio/pwm_virtual.h"
#include "../../../core/drivers/bus/gpio/gpio_core.h"
#include "../../../core/drivers/bus/gpio/gpio_event.h"
#include "../../../core/drivers/bus/gpio/gpio_debounce.h"
#include "../../../core/drivers/bus/gpio/gpio_virtual.h"
#include "../../../core/drivers/bus/gpio/pinctrl_core.h"
#include "bharat/uapi/sys_errno.h"

static int g_failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        g_failures++; \
    } \
} while (0)

#define OWNER_A 0x1001u
#define OWNER_B 0x2002u
#define OWNER_C 0x3003u
#define OWNER_G 0x6006u
#define OWNER_P 0x7007u

#define DEF_CLOCK 1000000u
#define DEF_WIDTH 16u
#define DEF_MASK  0x1u /* divide by 1 only */

static void reset_all(void) {
    (void)bh_pwm_core_reset();
    (void)bh_gpio_core_reset();
    (void)bh_gpio_event_reset();
    (void)bh_gpio_debounce_reset_all();
    (void)bh_pinctrl_reset();
}

static int make_pwm(bh_pwm_virtual_t *v, uint32_t chans, uint32_t clock_hz,
                    uint32_t width, uint32_t mask, uint32_t caps,
                    bh_pwm_controller_id_t *id) {
    bh_pwm_virtual_config_t cfg;
    cfg.num_channels = chans;
    cfg.source_clock_hz = clock_hz;
    cfg.counter_width_bits = width;
    cfg.min_period_ticks = 0u;
    cfg.max_period_ticks = 0u;
    cfg.clock_divisor_mask = mask;
    cfg.capabilities = caps;
    cfg.timer_group = NULL;
    cfg.channel_capabilities = NULL;
    cfg.pinmaps = NULL;
    if (bh_pwm_virtual_init(v, &cfg) != 0) return -1;
    if (bh_pwm_virtual_register(v, id) != 0) return -1;
    return 0;
}

static bh_pwm_config_t cfg_ticks(uint32_t period, uint32_t duty, bool enable) {
    bh_pwm_config_t c = {0};
    c.flags = BH_PWM_CFG_PERIOD_TICKS | BH_PWM_CFG_DUTY_TICKS |
              (enable ? BH_PWM_CFG_ENABLE : 0u);
    c.period_ticks = period;
    c.duty_ticks = duty;
    return c;
}

static bh_pwm_config_t cfg_permille(uint32_t period, uint32_t permille, bool enable) {
    bh_pwm_config_t c = {0};
    c.flags = BH_PWM_CFG_PERIOD_TICKS | BH_PWM_CFG_DUTY_PERMILLE |
              (enable ? BH_PWM_CFG_ENABLE : 0u);
    c.period_ticks = period;
    c.duty_permille = permille;
    return c;
}

/* 1. Controller registration and capability discovery. */
static void test_controller_registration(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_controller_info_t info;
    bh_pwm_controller_caps_t caps;
    reset_all();
    CHECK(make_pwm(&v, 4u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(id != 0u);
    CHECK(bh_pwm_controller_get_info(id, &info) == 0);
    CHECK(info.controller_id == id);
    CHECK(info.num_channels == 4u);
    CHECK(info.owned_channels == 0u);
    CHECK(info.source_clock_hz == DEF_CLOCK);
    CHECK(info.counter_width_bits == DEF_WIDTH);
    CHECK(bh_pwm_controller_get_capabilities(id, &caps) == 0);
    CHECK(caps.num_channels == 4u);
    CHECK(caps.source_clock_hz == DEF_CLOCK);
    CHECK(caps.counter_width_bits == DEF_WIDTH);
    CHECK(caps.min_period_ticks == 1u);
    CHECK(caps.max_period_ticks == 65535u);
    CHECK(caps.clock_divisor_mask == DEF_MASK);
    CHECK(caps.capabilities & BH_PWM_CAP_ACTIVE_HIGH);
    CHECK(caps.capabilities & BH_PWM_CAP_ACTIVE_LOW);
    CHECK(caps.capabilities & BH_PWM_CAP_SAFE_DISABLE);
    CHECK(caps.capabilities & BH_PWM_CAP_HW_FAULT);
    CHECK(bh_pwm_controller_unregister(id) == 0);
    CHECK(bh_pwm_controller_unregister(id) == -SYS_ENODEV);
}

/* 2. Multiple controllers with independently numbered channels. */
static void test_multiple_controllers(void) {
    bh_pwm_virtual_t v1;
    bh_pwm_virtual_t v2;
    bh_pwm_controller_id_t id1 = 0u;
    bh_pwm_controller_id_t id2 = 0u;
    bh_pwm_handle_t h1;
    bh_pwm_handle_t h2;
    uint32_t active = 0u;
    uint32_t capacity = 0u;
    reset_all();
    CHECK(make_pwm(&v1, 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id1) == 0);
    CHECK(make_pwm(&v2, 4u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id2) == 0);
    CHECK(id1 != id2);
    CHECK(bh_pwm_controller_count(&active, &capacity) == 0);
    CHECK(active == 2u);
    CHECK(capacity == BH_PWM_MAX_CONTROLLERS);
    CHECK(bh_pwm_channel_acquire(id1, 0u, OWNER_A, &h1) == 0);
    CHECK(bh_pwm_channel_acquire(id2, 0u, OWNER_B, &h2) == 0);
    CHECK(h1.controller_id != h2.controller_id);
    CHECK(h1.channel == h2.channel);
    CHECK(bh_pwm_channel_release(&h1) == 0);
    CHECK(bh_pwm_channel_release(&h2) == 0);
}

/* 3. Channel acquisition, discovery and release with resource reuse. */
static void test_channel_acquire_release(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_handle_t h2;
    bh_pwm_channel_info_t info;
    bool avail = false;
    uint32_t gen1 = 0u;
    uint32_t gen2 = 0u;
    reset_all();
    CHECK(make_pwm(&v, 4u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_is_available(id, 2u, &avail) == 0 && avail);
    CHECK(bh_pwm_channel_acquire(id, 2u, OWNER_A, &h) == 0);
    CHECK(h.controller_id == id && h.channel == 2u && h.owner == OWNER_A);
    CHECK(h.generation != 0u);
    gen1 = h.generation;
    CHECK(bh_pwm_channel_is_available(id, 2u, &avail) == 0 && !avail);
    CHECK(bh_pwm_channel_get_info(id, 2u, &info) == 0);
    CHECK(info.owned && !info.available && !info.enabled && !info.faulted);
    CHECK(info.capabilities != 0u);
    CHECK(bh_pwm_channel_get_config(&h, &(bh_pwm_config_t){0}) == -SYS_ENOENT);
    CHECK(bh_pwm_channel_release(&h) == 0);
    CHECK(h.controller_id == 0u && h.channel == 0u && h.generation == 0u && h.owner == 0u);
    CHECK(bh_pwm_channel_is_available(id, 2u, &avail) == 0 && avail);
    CHECK(bh_pwm_channel_acquire(id, 2u, OWNER_B, &h2) == 0);
    gen2 = h2.generation;
    CHECK(gen2 > gen1);
    CHECK(bh_pwm_channel_release(&h2) == 0);
}

/* 4. Duplicate channel claim rejection (before backend). */
static void test_duplicate_claim(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h1;
    bh_pwm_handle_t h2;
    uint32_t calls;
    reset_all();
    CHECK(make_pwm(&v, 4u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 1u, OWNER_A, &h1) == 0);
    calls = v.backend_calls;
    CHECK(bh_pwm_channel_acquire(id, 1u, OWNER_B, &h2) == -SYS_EBUSY);
    CHECK(bh_pwm_channel_acquire(id, 1u, OWNER_A, &h2) == -SYS_EBUSY);
    CHECK(v.backend_calls == calls);
    CHECK(bh_pwm_channel_release(&h1) == 0);
}

/* 5. Wrong-owner operation rejection (before backend). */
static void test_wrong_owner(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_handle_t forged;
    bh_pwm_config_t cfg = cfg_ticks(1000u, 500u, false);
    uint32_t calls;
    reset_all();
    CHECK(make_pwm(&v, 4u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0);
    forged.controller_id = h.controller_id;
    forged.channel = h.channel;
    forged.generation = h.generation;
    forged.owner = OWNER_B;
    calls = v.backend_calls;
    CHECK(bh_pwm_channel_configure(&forged, &cfg, NULL) == -SYS_EPERM);
    CHECK(bh_pwm_channel_set_duty_ticks(&forged, 100u, NULL) == -SYS_EPERM);
    CHECK(bh_pwm_channel_enable(&forged) == -SYS_EPERM);
    CHECK(bh_pwm_channel_disable(&forged) == -SYS_EPERM);
    CHECK(bh_pwm_channel_get_config(&forged, &(bh_pwm_config_t){0}) == -SYS_EPERM);
    CHECK(bh_pwm_channel_release(&forged) == -SYS_EPERM);
    CHECK(v.backend_calls == calls);
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 6. Stale channel handle rejection after release and reuse. */
static void test_stale_handle(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t old_h;
    bh_pwm_handle_t saved;
    bh_pwm_handle_t new_h;
    bh_pwm_config_t cfg = cfg_ticks(1000u, 500u, true);
    uint32_t calls;
    bool valid = true;
    reset_all();
    CHECK(make_pwm(&v, 4u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 1u, OWNER_A, &old_h) == 0);
    saved = old_h;
    CHECK(bh_pwm_channel_release(&old_h) == 0);
    CHECK(bh_pwm_channel_acquire(id, 1u, OWNER_B, &new_h) == 0);
    calls = v.backend_calls;
    CHECK(bh_pwm_channel_configure(&saved, &cfg, NULL) == -SYS_ENOENT);
    CHECK(bh_pwm_channel_set_duty_ticks(&saved, 10u, NULL) == -SYS_ENOENT);
    CHECK(bh_pwm_channel_enable(&saved) == -SYS_ENOENT);
    CHECK(bh_pwm_channel_disable(&saved) == -SYS_ENOENT);
    CHECK(bh_pwm_channel_release(&saved) == -SYS_ENOENT);
    CHECK(bh_pwm_channel_get_config(&saved, &(bh_pwm_config_t){0}) == -SYS_ENOENT);
    CHECK(v.backend_calls == calls);
    CHECK(bh_pwm_handle_is_valid(&saved, &valid) == 0 && !valid);
    CHECK(bh_pwm_handle_is_valid(&new_h, &valid) == 0 && valid);
    CHECK(bh_pwm_channel_release(&new_h) == 0);
}

/* 7. Invalid controller identity. */
static void test_invalid_controller(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t bad;
    bh_pwm_config_t cfg = cfg_ticks(1000u, 500u, false);
    reset_all();
    CHECK(make_pwm(&v, 4u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(0xDEADu, 0u, OWNER_A, &bad) == -SYS_ENODEV);
    bad.controller_id = 0xDEADu;
    bad.channel = 0u;
    bad.generation = 1u;
    bad.owner = OWNER_A;
    CHECK(bh_pwm_channel_configure(&bad, &cfg, NULL) == -SYS_ENODEV);
    CHECK(bh_pwm_channel_release(&bad) == -SYS_ENODEV);
    bad.controller_id = 0u;
    CHECK(bh_pwm_channel_configure(&bad, &cfg, NULL) == -SYS_ENOENT);
    bad.controller_id = id;
    bad.channel = 99u;
    CHECK(bh_pwm_channel_configure(&bad, &cfg, NULL) == -SYS_EINVAL);
}

/* 8. Invalid channel number. */
static void test_invalid_channel(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bool avail = false;
    uint32_t calls;
    reset_all();
    CHECK(make_pwm(&v, 4u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    calls = v.backend_calls;
    CHECK(bh_pwm_channel_acquire(id, 4u, OWNER_A, &h) == -SYS_EINVAL);
    CHECK(bh_pwm_channel_acquire(id, 99u, OWNER_A, &h) == -SYS_EINVAL);
    CHECK(bh_pwm_channel_acquire(id, BH_PWM_MAX_CHANNELS_PER_CONTROLLER,
                                 OWNER_A, &h) == -SYS_EINVAL);
    CHECK(bh_pwm_channel_is_available(id, 4u, &avail) == -SYS_EINVAL);
    CHECK(bh_pwm_channel_get_info(id, 4u, NULL) == -SYS_EINVAL);
    CHECK(v.backend_calls == calls);
}

/* 9. Zero period rejection (before backend). */
static void test_zero_period(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg;
    uint32_t calls;
    reset_all();
    CHECK(make_pwm(&v, 4u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    calls = v.backend_calls;
    cfg = cfg_ticks(0u, 0u, false);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    cfg = cfg_ticks(0u, 0u, true);
    cfg.period_ns = 0u;
    cfg.flags = BH_PWM_CFG_PERIOD_NS | BH_PWM_CFG_DUTY_TICKS;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    cfg.flags = BH_PWM_CFG_PERIOD_FREQ | BH_PWM_CFG_DUTY_TICKS;
    cfg.frequency_hz = 0u;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    CHECK(v.backend_calls == calls);
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 10. Invalid duty cycle rejection (before backend). */
static void test_invalid_duty(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg;
    uint32_t calls;
    reset_all();
    CHECK(make_pwm(&v, 4u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    calls = v.backend_calls;
    cfg = cfg_ticks(1000u, 1001u, false);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    cfg = cfg_permille(1000u, 1001u, false);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    cfg = cfg_ticks(1000u, 500u, false);
    cfg.flags = BH_PWM_CFG_PERIOD_TICKS; /* no duty selector */
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    cfg.flags = BH_PWM_CFG_PERIOD_TICKS | BH_PWM_CFG_PERIOD_NS |
                BH_PWM_CFG_DUTY_TICKS;
    cfg.period_ns = 1000u;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    CHECK(v.backend_calls == calls);
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 11. Zero-percent duty. */
static void test_zero_duty(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg = cfg_permille(1000u, 0u, true);
    bh_pwm_apply_result_t res;
    bool level = true;
    bool enabled = true;
    reset_all();
    CHECK(make_pwm(&v, 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0);
    CHECK(res.duty_ticks == 0u && res.period_ticks == 1000u);
    CHECK(bh_pwm_virtual_get_timing(&v, 0u, NULL, NULL, &enabled) == 0 && enabled);
    CHECK(bh_pwm_virtual_sample(&v, 0u, 0u, &level) == 0 && !level);
    CHECK(bh_pwm_virtual_sample(&v, 0u, 500u, &level) == 0 && !level);
    CHECK(bh_pwm_virtual_advance(&v, 123u) == 0);
    CHECK(bh_pwm_virtual_get_output(&v, 0u, &level) == 0 && !level);
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 12. Full-duty operation. */
static void test_full_duty(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg = cfg_permille(1000u, 1000u, true);
    bh_pwm_apply_result_t res;
    bool level = false;
    uint32_t phase;
    reset_all();
    CHECK(make_pwm(&v, 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0);
    CHECK(res.duty_ticks == 1000u);
    for (phase = 0u; phase < 1000u; phase += 97u) {
        CHECK(bh_pwm_virtual_sample(&v, 0u, phase, &level) == 0 && level);
    }
    CHECK(bh_pwm_virtual_sample(&v, 0u, 999u, &level) == 0 && level);
    /* Ticks equal to period is also full duty. */
    cfg = cfg_ticks(1000u, 1000u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0 && res.duty_ticks == 1000u);
    CHECK(bh_pwm_virtual_sample(&v, 0u, 0u, &level) == 0 && level);
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 13. Frequency calculation with duty duration. */
static void test_frequency_calc(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg = {0};
    bh_pwm_apply_result_t res;
    reset_all();
    CHECK(make_pwm(&v, 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    cfg.flags = BH_PWM_CFG_PERIOD_FREQ | BH_PWM_CFG_DUTY_NS | BH_PWM_CFG_ENABLE;
    cfg.frequency_hz = 1000u;   /* 1 MHz / 1 kHz = 1000 ticks */
    cfg.duty_ns = 250000u;      /* 250 us = 250 ticks */
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0);
    CHECK(res.period_ticks == 1000u);
    CHECK(res.duty_ticks == 250u);
    CHECK(res.clock_divisor == 1u);
    CHECK(res.requires_stop == false);
    /* Time-based period and duty duration. */
    cfg.flags = BH_PWM_CFG_PERIOD_NS | BH_PWM_CFG_DUTY_NS;
    cfg.period_ns = 2000000u;   /* 2 ms = 2000 ticks */
    cfg.duty_ns = 500000u;      /* 0.5 ms = 500 ticks */
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0);
    CHECK(res.period_ticks == 2000u);
    CHECK(res.duty_ticks == 500u);
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 14. Integer overflow and underflow rejection. */
static void test_overflow_underflow(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg;
    uint32_t calls;
    reset_all();
    /* 4 GHz clock and a huge nanosecond period overflow the 32-bit quotient. */
    CHECK(make_pwm(&v, 2u, 4000000000u, 32u, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    calls = v.backend_calls;
    cfg = cfg_ticks(1000u, 100u, false);
    cfg.flags = BH_PWM_CFG_PERIOD_NS | BH_PWM_CFG_DUTY_TICKS;
    cfg.period_ns = 0xFFFFFFFFu;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    cfg.period_ns = 1000000u; /* 4,000,000 ticks at 4 GHz, fits in 32 bits */
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0);
    /* Duty duration greater than period. */
    cfg.flags = BH_PWM_CFG_PERIOD_NS | BH_PWM_CFG_DUTY_NS;
    cfg.period_ns = 1000u;
    cfg.duty_ns = 1001u;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    CHECK(v.backend_calls > calls);
    CHECK(bh_pwm_channel_release(&h) == 0);

    /* Underflow: a positive duty duration smaller than one tick. */
    reset_all();
    CHECK(make_pwm(&v, 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    calls = v.backend_calls;
    cfg.flags = BH_PWM_CFG_PERIOD_NS | BH_PWM_CFG_DUTY_NS;
    cfg.period_ns = 100000u; /* 100 ticks at 1 MHz */
    cfg.duty_ns = 1u;        /* rounds to 0 ticks */
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    cfg.duty_ns = 100001u;   /* greater than period */
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    CHECK(v.backend_calls == calls);
    CHECK(bh_pwm_channel_release(&h) == 0);

    /* Counter width limits reject large tick values. */
    reset_all();
    CHECK(make_pwm(&v, 2u, DEF_CLOCK, 10u, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    calls = v.backend_calls;
    cfg = cfg_ticks(0xFFFFFFFFu, 10u, false);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    cfg = cfg_ticks(1024u, 10u, false);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    CHECK(v.backend_calls == calls);
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 15. Clock divisor boundaries and automatic divisor selection. */
static void test_clock_divisors(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg;
    bh_pwm_apply_result_t res;
    uint32_t calls;
    reset_all();
    CHECK(make_pwm(&v, 2u, DEF_CLOCK, 10u, 0x1Fu, 0u, &id) == 0); /* 1..16 */
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);

    calls = v.backend_calls;
    cfg = cfg_ticks(1000u, 100u, false);
    cfg.clock_divisor = 3u; /* not a power of two */
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_ENOSYS);
    cfg.clock_divisor = 32u; /* not in mask */
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_ENOSYS);
    CHECK(v.backend_calls == calls);

    /* Explicit divisor 4: 1 MHz / 4 = 250 kHz -> 1 ms = 250 ticks. */
    cfg.flags = BH_PWM_CFG_PERIOD_NS | BH_PWM_CFG_DUTY_PERMILLE;
    cfg.period_ns = 1000000u;
    cfg.duty_permille = 500u;
    cfg.clock_divisor = 4u;
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0);
    CHECK(res.period_ticks == 250u);
    CHECK(res.duty_ticks == 125u);
    CHECK(res.clock_divisor == 4u);

    /* Frequency too high for divisor 1..16 -> rejected. */
    calls = v.backend_calls;
    cfg.flags = BH_PWM_CFG_PERIOD_FREQ | BH_PWM_CFG_DUTY_PERMILLE;
    cfg.frequency_hz = 100u; /* at divisor 16: 62.5k / 100 = 625 > 1023? no */
    cfg.clock_divisor = 4u;  /* 250k / 100 = 2500 > 1023 ticks */
    cfg.duty_permille = 500u;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);

    /* Automatic divisor picks 16 for 100 Hz within 10-bit range. */
    cfg.clock_divisor = 0u;
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0);
    CHECK(res.clock_divisor == 16u);
    CHECK(res.period_ticks == 625u);
    CHECK(res.duty_ticks == 312u);
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 16. Counter-width and minimum period limits. */
static void test_counter_width_limits(void) {
    bh_pwm_virtual_t v;
    bh_pwm_virtual_config_t vcfg;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg;
    bh_pwm_apply_result_t res;
    uint32_t calls;
    reset_all();
    vcfg.num_channels = 2u;
    vcfg.source_clock_hz = DEF_CLOCK;
    vcfg.counter_width_bits = 10u;
    vcfg.min_period_ticks = 10u;
    vcfg.max_period_ticks = 0u;
    vcfg.clock_divisor_mask = DEF_MASK;
    vcfg.capabilities = 0u;
    vcfg.timer_group = NULL;
    vcfg.channel_capabilities = NULL;
    vcfg.pinmaps = NULL;
    CHECK(bh_pwm_virtual_init(&v, &vcfg) == 0);
    CHECK(bh_pwm_virtual_register(&v, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    calls = v.backend_calls;
    cfg = cfg_ticks(9u, 5u, false);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    cfg = cfg_ticks(1024u, 5u, false);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EINVAL);
    CHECK(v.backend_calls == calls);
    cfg = cfg_ticks(10u, 5u, false);
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0 && res.period_ticks == 10u);
    cfg = cfg_ticks(1023u, 1023u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0 && res.period_ticks == 1023u);
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 17/27. Unsupported polarity and feature-disabled capabilities. */
static void test_unsupported_features(void) {
    bh_pwm_virtual_t v;
    bh_pwm_virtual_config_t vcfg;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg = cfg_ticks(1000u, 500u, false);
    uint32_t calls;
    uint32_t chan_caps[2];
    reset_all();
    /* Only active-high is supported; no sync/deadtime/one-shot/emergency. */
    vcfg.num_channels = 2u;
    vcfg.source_clock_hz = DEF_CLOCK;
    vcfg.counter_width_bits = DEF_WIDTH;
    vcfg.min_period_ticks = 0u;
    vcfg.max_period_ticks = 0u;
    vcfg.clock_divisor_mask = DEF_MASK;
    vcfg.capabilities = BH_PWM_CAP_ACTIVE_HIGH;
    chan_caps[0] = BH_PWM_CAP_ACTIVE_HIGH;
    chan_caps[1] = BH_PWM_CAP_ACTIVE_HIGH | BH_PWM_CAP_ACTIVE_LOW |
                   BH_PWM_CAP_COMPLEMENTARY | BH_PWM_CAP_ONE_SHOT;
    vcfg.timer_group = NULL;
    vcfg.channel_capabilities = chan_caps;
    vcfg.pinmaps = NULL;
    CHECK(bh_pwm_virtual_init(&v, &vcfg) == 0);
    CHECK(bh_pwm_virtual_register(&v, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    calls = v.backend_calls;

    cfg.polarity = (uint8_t)BH_PWM_POLARITY_ACTIVE_LOW;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_ENOSYS);
    cfg = cfg_ticks(1000u, 500u, false);
    cfg.flags |= BH_PWM_CFG_COMPLEMENTARY;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_ENOSYS);
    cfg = cfg_ticks(1000u, 500u, false);
    cfg.flags |= BH_PWM_CFG_ONE_SHOT;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_ENOSYS);
    cfg = cfg_ticks(1000u, 500u, false);
    cfg.deadtime_ticks = 10u;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_ENOSYS);
    CHECK(bh_pwm_channel_emergency_stop(&h) == -SYS_ENOSYS);
    CHECK(v.backend_calls == calls);
    cfg = cfg_ticks(1000u, 500u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0);
    CHECK(bh_pwm_channel_release(&h) == 0);

    /* Per-channel capabilities allow active-low only on channel 1. */
    CHECK(bh_pwm_channel_acquire(id, 1u, OWNER_B, &h) == 0);
    cfg = cfg_ticks(1000u, 500u, true);
    cfg.polarity = (uint8_t)BH_PWM_POLARITY_ACTIVE_LOW;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0);
    cfg.deadtime_ticks = 5u;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_ENOSYS);
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 18. Shared timer period conflict and independent channel configuration. */
static void test_shared_timer_conflict(void) {
    bh_pwm_virtual_t v;
    bh_pwm_virtual_config_t vcfg;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h0;
    bh_pwm_handle_t h1;
    bh_pwm_config_t cfg;
    uint8_t groups[2];
    uint32_t calls;
    reset_all();
    groups[0] = 0u;
    groups[1] = 0u; /* both channels share one timer/period register */
    vcfg.num_channels = 2u;
    vcfg.source_clock_hz = DEF_CLOCK;
    vcfg.counter_width_bits = DEF_WIDTH;
    vcfg.min_period_ticks = 0u;
    vcfg.max_period_ticks = 0u;
    vcfg.clock_divisor_mask = DEF_MASK;
    vcfg.capabilities = 0u;
    vcfg.timer_group = groups;
    vcfg.channel_capabilities = NULL;
    vcfg.pinmaps = NULL;
    CHECK(bh_pwm_virtual_init(&v, &vcfg) == 0);
    CHECK(bh_pwm_virtual_register(&v, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h0) == 0);
    CHECK(bh_pwm_channel_acquire(id, 1u, OWNER_A, &h1) == 0);
    cfg = cfg_ticks(1000u, 500u, true);
    CHECK(bh_pwm_channel_configure(&h0, &cfg, NULL) == 0);
    calls = v.backend_calls;
    cfg = cfg_ticks(2000u, 500u, true);
    CHECK(bh_pwm_channel_configure(&h1, &cfg, NULL) == -SYS_EBUSY);
    CHECK(v.backend_calls == calls);
    cfg = cfg_ticks(1000u, 250u, true);
    CHECK(bh_pwm_channel_configure(&h1, &cfg, NULL) == 0);
    calls = v.backend_calls;
    cfg = cfg_ticks(1500u, 250u, true);
    CHECK(bh_pwm_channel_configure(&h0, &cfg, NULL) == -SYS_EBUSY);
    CHECK(v.backend_calls == calls);
    CHECK(bh_pwm_channel_disable(&h1) == 0);
    CHECK(bh_pwm_channel_configure(&h0, &cfg, NULL) == 0);
    CHECK(bh_pwm_channel_release(&h0) == 0);
    CHECK(bh_pwm_channel_release(&h1) == 0);

    /* Independent channels may use different periods. */
    reset_all();
    CHECK(make_pwm(&v, 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h0) == 0);
    CHECK(bh_pwm_channel_acquire(id, 1u, OWNER_A, &h1) == 0);
    cfg = cfg_ticks(1000u, 250u, true);
    CHECK(bh_pwm_channel_configure(&h0, &cfg, NULL) == 0);
    cfg = cfg_ticks(2000u, 1500u, true);
    CHECK(bh_pwm_channel_configure(&h1, &cfg, NULL) == 0);
    CHECK(bh_pwm_channel_release(&h0) == 0);
    CHECK(bh_pwm_channel_release(&h1) == 0);
}

/* 19. Independent channel configuration and polarity. */
static void test_independent_channels(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h0;
    bh_pwm_handle_t h1;
    bh_pwm_config_t cfg;
    bh_pwm_config_t out;
    bool level = false;
    uint32_t period = 0u;
    uint32_t duty = 0u;
    reset_all();
    CHECK(make_pwm(&v, 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h0) == 0);
    CHECK(bh_pwm_channel_acquire(id, 1u, OWNER_B, &h1) == 0);
    cfg = cfg_ticks(1000u, 250u, true);
    CHECK(bh_pwm_channel_configure(&h0, &cfg, NULL) == 0);
    cfg = cfg_ticks(2000u, 1500u, true);
    cfg.polarity = (uint8_t)BH_PWM_POLARITY_ACTIVE_LOW;
    CHECK(bh_pwm_channel_configure(&h1, &cfg, NULL) == 0);
    CHECK(bh_pwm_channel_get_config(&h0, &out) == 0);
    CHECK(out.period_ticks == 1000u && out.duty_ticks == 250u);
    CHECK(out.polarity == (uint8_t)BH_PWM_POLARITY_ACTIVE_HIGH);
    CHECK(bh_pwm_channel_get_config(&h1, &out) == 0);
    CHECK(out.period_ticks == 2000u && out.duty_ticks == 1500u);
    CHECK(out.polarity == (uint8_t)BH_PWM_POLARITY_ACTIVE_LOW);
    CHECK(bh_pwm_virtual_get_timing(&v, 0u, &period, &duty, NULL) == 0);
    CHECK(period == 1000u && duty == 250u);
    CHECK(bh_pwm_virtual_get_timing(&v, 1u, &period, &duty, NULL) == 0);
    CHECK(period == 2000u && duty == 1500u);
    /* Channel 0 active high, channel 1 active low. */
    CHECK(bh_pwm_virtual_sample(&v, 0u, 0u, &level) == 0 && level);
    CHECK(bh_pwm_virtual_sample(&v, 1u, 0u, &level) == 0 && !level);
    CHECK(bh_pwm_channel_release(&h0) == 0);
    CHECK(bh_pwm_channel_release(&h1) == 0);
}

/* 20. Explicit output enable and disable. */
static void test_enable_disable(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg = cfg_ticks(1000u, 500u, false);
    bh_pwm_apply_result_t res;
    bool enabled = true;
    bool level = true;
    uint32_t enables;
    uint32_t disables;
    reset_all();
    CHECK(make_pwm(&v, 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    enables = v.enable_calls;
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0);
    CHECK(v.enable_calls == enables);
    CHECK(bh_pwm_virtual_get_timing(&v, 0u, NULL, NULL, &enabled) == 0 && !enabled);
    CHECK(bh_pwm_virtual_get_output(&v, 0u, &level) == 0 && !level);
    CHECK(bh_pwm_channel_enable(&h) == 0);
    CHECK(v.enable_calls == enables + 1u);
    CHECK(bh_pwm_virtual_get_timing(&v, 0u, NULL, NULL, &enabled) == 0 && enabled);
    CHECK(bh_pwm_channel_enable(&h) == 0); /* already enabled: no backend call */
    CHECK(v.enable_calls == enables + 1u);
    disables = v.disable_calls;
    CHECK(bh_pwm_channel_disable(&h) == 0);
    CHECK(v.disable_calls == disables + 1u);
    CHECK(bh_pwm_virtual_get_timing(&v, 0u, NULL, NULL, &enabled) == 0 && !enabled);
    CHECK(bh_pwm_virtual_get_output(&v, 0u, &level) == 0 && !level);
    CHECK(bh_pwm_channel_disable(&h) == 0);
    CHECK(v.disable_calls == disables + 1u);
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 21. Duty update during active operation and period update semantics. */
static void test_active_updates(void) {
    bh_pwm_virtual_t v;
    bh_pwm_virtual_config_t vcfg;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg;
    bh_pwm_apply_result_t res;
    bool level = false;
    uint32_t disables;
    uint32_t calls;
    reset_all();
    CHECK(make_pwm(&v, 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    cfg = cfg_ticks(1000u, 250u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0);
    disables = v.disable_calls;
    CHECK(bh_pwm_channel_set_duty_ticks(&h, 750u, &res) == 0);
    CHECK(res.requires_stop == false && res.synchronized == false);
    CHECK(res.duty_ticks == 750u);
    CHECK(v.disable_calls == disables); /* no stop for a duty update */
    CHECK(bh_pwm_virtual_sample(&v, 0u, 700u, &level) == 0 && level);
    CHECK(bh_pwm_virtual_sample(&v, 0u, 800u, &level) == 0 && !level);
    calls = v.backend_calls;
    CHECK(bh_pwm_channel_set_duty_ticks(&h, 1001u, &res) == -SYS_EINVAL);
    CHECK(v.backend_calls == calls);

    /* Period update on an active channel with sync capability: no stop. */
    disables = v.disable_calls;
    cfg = cfg_ticks(2000u, 500u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0);
    CHECK(res.requires_stop == false);
    CHECK(res.synchronized == true);
    CHECK(v.disable_calls == disables);
    CHECK(v.sync_calls > 0u);
    CHECK(bh_pwm_channel_release(&h) == 0);

    /* A controller without sync/period-update reports that a stop is needed. */
    reset_all();
    vcfg.num_channels = 1u;
    vcfg.source_clock_hz = DEF_CLOCK;
    vcfg.counter_width_bits = DEF_WIDTH;
    vcfg.min_period_ticks = 0u;
    vcfg.max_period_ticks = 0u;
    vcfg.clock_divisor_mask = DEF_MASK;
    vcfg.capabilities = BH_PWM_CAP_ACTIVE_HIGH | BH_PWM_CAP_ACTIVE_LOW;
    vcfg.timer_group = NULL;
    vcfg.channel_capabilities = NULL;
    vcfg.pinmaps = NULL;
    CHECK(bh_pwm_virtual_init(&v, &vcfg) == 0);
    CHECK(bh_pwm_virtual_register(&v, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    cfg = cfg_ticks(1000u, 500u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0);
    disables = v.disable_calls;
    cfg = cfg_ticks(3000u, 500u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0);
    CHECK(res.requires_stop == true);
    CHECK(v.disable_calls == disables + 1u);
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 22. Configuration failure, rollback and fault marking. */
static void test_failure_rollback(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg;
    bh_pwm_config_t out;
    bh_pwm_apply_result_t res;
    bool enabled = false;
    bool faulted = false;
    uint32_t calls;
    reset_all();
    CHECK(make_pwm(&v, 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    cfg = cfg_ticks(1000u, 500u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == 0);

    /* One-shot failure: rollback restores the previous duty. */
    v.fail_duty_once_mask = 1u << 0;
    cfg = cfg_ticks(1000u, 200u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == -SYS_EIO);
    CHECK(res.rollback_failed == false);
    CHECK(bh_pwm_channel_get_config(&h, &out) == 0 && out.duty_ticks == 500u);
    CHECK(bh_pwm_channel_get_status(&h, &enabled, &faulted) == 0);
    CHECK(enabled && !faulted);
    CHECK(bh_pwm_virtual_get_timing(&v, 0u, NULL, NULL, &enabled) == 0 && enabled);
    CHECK(bh_pwm_virtual_get_output(&v, 0u, &(bool){false}) == 0);

    /* Enable failure on first activation rolls back to the inactive state. */
    v.fail_enable_once_mask = 1u << 0;
    cfg = cfg_ticks(1000u, 400u, false);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0); /* disable first */
    CHECK(bh_pwm_channel_disable(&h) == 0);
    v.fail_enable_once_mask = 1u << 0;
    cfg = cfg_ticks(1000u, 400u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == -SYS_EIO);
    CHECK(bh_pwm_channel_get_config(&h, &out) == 0 && out.duty_ticks == 400u);
    CHECK(bh_pwm_virtual_get_timing(&v, 0u, NULL, NULL, &enabled) == 0 && !enabled);

    /* Persistent failure: rollback also fails and the channel is faulted. */
    CHECK(bh_pwm_channel_enable(&h) == 0);
    v.fail_duty_mask = 1u << 0;
    cfg = cfg_ticks(1000u, 100u, true);
    calls = v.backend_calls;
    CHECK(bh_pwm_channel_configure(&h, &cfg, &res) == -SYS_EIO);
    CHECK(res.rollback_failed == true);
    CHECK(v.backend_calls > calls);
    CHECK(bh_pwm_channel_get_status(&h, &enabled, &faulted) == 0 && faulted);
    CHECK(bh_pwm_channel_set_duty_ticks(&h, 50u, NULL) == -SYS_EIO);
    {
        uint32_t fault = 0u;
        CHECK(bh_pwm_channel_get_fault(&h, &fault) == 0);
        CHECK((fault & BH_PWM_FAULT_ROLLBACK) != 0u);
    }
    v.fail_duty_mask = 0u;
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 23. GPIO/PWM pinmux conflict, rollback and pin release. */
static void test_pinmux_conflict(void) {
    bh_gpio_virtual_t gv;
    bh_gpio_virtual_config_t gcfg;
    bh_gpio_controller_id_t gid = 0u;
    bh_pinctrl_desc_t pdesc;
    bh_pinctrl_id_t pid = 0u;
    bh_gpio_handle_t gh;
    bh_gpio_handle_t gh2;
    bh_pwm_virtual_t pv;
    bh_pwm_virtual_config_t pcfg;
    bh_pwm_controller_id_t pid_ctrl = 0u;
    bh_pwm_handle_t ph;
    bh_pwm_handle_t ph_internal;
    bh_pwm_pinmap_t maps[2];
    bh_pinmux_config_t safe;
    bh_pinmux_config_t mux_out;
    bool avail = false;
    uint32_t calls;
    reset_all();

    gcfg.num_pins = 4u;
    gcfg.capabilities = 0u;
    gcfg.initial_input_mask = 0u;
    gcfg.initial_output_mask = 0u;
    CHECK(bh_gpio_virtual_init(&gv, &gcfg) == 0);
    CHECK(bh_gpio_virtual_register(&gv, &gid) == 0);

    pdesc.name = "virtual-pinctrl";
    pdesc.ctx = &gv;
    pdesc.ops = &bh_gpio_virtual_pinctrl_ops;
    pdesc.num_pins = 4u;
    pdesc.num_functions = 4u;
    pdesc.capabilities = BH_GPIO_CAP_PULL_UP;
    pdesc.gpio_controller_id = gid;
    CHECK(bh_pinctrl_controller_register(&pdesc, &pid) == 0);

    safe = bh_pinmux_safe_default();
    maps[0].pinctrl_id = pid;
    maps[0].pin = 0u;
    maps[0].function = 2u;
    maps[0].electrical.pull = BH_GPIO_PULL_UP;
    maps[0].electrical.drive = BH_GPIO_DRIVE_DEFAULT;
    maps[0].electrical.open_drain = false;
    maps[0].electrical.active_low = false;
    maps[1].pinctrl_id = 0u; /* internal channel without a physical pin */
    maps[1].pin = 0u;
    maps[1].function = 0u;
    maps[1].electrical = safe.electrical;

    pcfg.num_channels = 2u;
    pcfg.source_clock_hz = DEF_CLOCK;
    pcfg.counter_width_bits = DEF_WIDTH;
    pcfg.min_period_ticks = 0u;
    pcfg.max_period_ticks = 0u;
    pcfg.clock_divisor_mask = DEF_MASK;
    pcfg.capabilities = 0u;
    pcfg.timer_group = NULL;
    pcfg.channel_capabilities = NULL;
    pcfg.pinmaps = maps;
    CHECK(bh_pwm_virtual_init(&pv, &pcfg) == 0);
    CHECK(bh_pwm_virtual_register(&pv, &pid_ctrl) == 0);

    /* A GPIO-owned pin rejects PWM acquisition before any PWM backend call. */
    CHECK(bh_gpio_pin_acquire(gid, 0u, OWNER_G, NULL, &gh) == 0);
    calls = pv.backend_calls;
    CHECK(bh_pwm_channel_acquire(pid_ctrl, 0u, OWNER_P, &ph) == -SYS_EBUSY);
    CHECK(pv.backend_calls == calls);

    /* Pinctrl electrical failure rolls back the alternate claim cleanly. */
    CHECK(bh_gpio_pin_release(&gh) == 0);
    gv.fail_pinctrl_electrical_once_mask = 1u << 0;
    CHECK(bh_pwm_channel_acquire(pid_ctrl, 0u, OWNER_P, &ph) == -SYS_EIO);
    CHECK(bh_gpio_pin_is_available(gid, 0u, &avail) == 0 && avail);

    /* PWM hardware failure after the pin claim rolls the pin back too. */
    pv.fail_disable_once_mask = 1u << 0;
    CHECK(bh_pwm_channel_acquire(pid_ctrl, 0u, OWNER_P, &ph) == -SYS_EIO);
    CHECK(bh_gpio_pin_is_available(gid, 0u, &avail) == 0 && avail);
    pv.fail_disable_once_mask = 0u;

    /* Successful acquisition claims the alternate function. */
    CHECK(bh_pwm_channel_acquire(pid_ctrl, 0u, OWNER_P, &ph) == 0);
    CHECK(bh_pinctrl_pin_get_config(pid, 0u, &mux_out) == 0);
    CHECK(mux_out.function == 2u);
    CHECK(bh_gpio_pin_acquire(gid, 0u, OWNER_G, NULL, &gh2) == -SYS_EBUSY);

    /* Internal channel without pin mapping acquires independently. */
    CHECK(bh_pwm_channel_acquire(pid_ctrl, 1u, OWNER_P, &ph_internal) == 0);

    /* Release restores the safe pin state and frees pinctrl ownership. */
    CHECK(bh_pwm_channel_release(&ph) == 0);
    CHECK(bh_pinctrl_pin_get_config(pid, 0u, &mux_out) == -SYS_ENOENT);
    CHECK(bh_gpio_virtual_get_output(&gv, 0u, &(bool){true}) == 0);
    CHECK(bh_gpio_pin_acquire(gid, 0u, OWNER_G, NULL, &gh) == 0);
    CHECK(bh_gpio_pin_release(&gh) == 0);
    CHECK(bh_pwm_channel_release(&ph_internal) == 0);
}

/* 24. Controller removal with active channels (safe shutdown). */
static void test_controller_removal(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h0;
    bh_pwm_handle_t h1;
    bh_pwm_config_t cfg;
    bool level = true;
    reset_all();
    CHECK(make_pwm(&v, 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h0) == 0);
    CHECK(bh_pwm_channel_acquire(id, 1u, OWNER_A, &h1) == 0);
    cfg = cfg_ticks(1000u, 500u, true);
    CHECK(bh_pwm_channel_configure(&h0, &cfg, NULL) == 0);
    cfg = cfg_ticks(1000u, 500u, true);
    cfg.flags |= BH_PWM_CFG_SAFE_HIGH;
    CHECK(bh_pwm_channel_configure(&h1, &cfg, NULL) == 0);
    CHECK(bh_pwm_virtual_get_output(&v, 1u, &level) == 0 && level);
    CHECK(bh_pwm_controller_unregister(id) == 0);
    /* Every channel was driven to its safe inactive state. */
    CHECK(bh_pwm_virtual_get_timing(&v, 0u, NULL, NULL, &level) == 0 && !level);
    CHECK(bh_pwm_virtual_get_output(&v, 0u, &level) == 0 && !level);
    CHECK(bh_pwm_virtual_get_output(&v, 1u, &level) == 0 && level);
    CHECK(bh_pwm_virtual_get_timing(&v, 1u, NULL, NULL, &level) == 0 && !level);
    /* Handles cannot reach the removed controller. */
    CHECK(bh_pwm_channel_configure(&h0, &cfg, NULL) == -SYS_ENODEV);
    CHECK(bh_pwm_channel_disable(&h1) == -SYS_ENODEV);
    CHECK(bh_pwm_channel_release(&h0) == -SYS_ENODEV);
    CHECK(bh_pwm_controller_get_info(id, NULL) == -SYS_ENODEV);
}

/* 25. Safe output-state restoration. */
static void test_safe_state(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg;
    bool level = false;
    reset_all();
    CHECK(make_pwm(&v, 1u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);

    /* Active-high, safe logical high -> raw high on disable. */
    cfg = cfg_ticks(1000u, 500u, true);
    cfg.flags |= BH_PWM_CFG_SAFE_HIGH;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0);
    CHECK(bh_pwm_channel_disable(&h) == 0);
    CHECK(bh_pwm_virtual_get_output(&v, 0u, &level) == 0 && level);

    /* Active-high, safe logical low -> raw low on disable. */
    cfg = cfg_ticks(1000u, 500u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0);
    CHECK(bh_pwm_channel_disable(&h) == 0);
    CHECK(bh_pwm_virtual_get_output(&v, 0u, &level) == 0 && !level);

    /* Active-low: inactive logical low -> raw high. */
    cfg = cfg_ticks(1000u, 500u, true);
    cfg.polarity = (uint8_t)BH_PWM_POLARITY_ACTIVE_LOW;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0);
    CHECK(bh_pwm_channel_disable(&h) == 0);
    CHECK(bh_pwm_virtual_get_output(&v, 0u, &level) == 0 && level);
    CHECK(bh_pwm_virtual_sample(&v, 0u, 0u, &level) == 0 && level);

    /* Active-low with safe logical high -> raw low. */
    cfg = cfg_ticks(1000u, 500u, true);
    cfg.polarity = (uint8_t)BH_PWM_POLARITY_ACTIVE_LOW;
    cfg.flags |= BH_PWM_CFG_SAFE_HIGH;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0);
    CHECK(bh_pwm_channel_disable(&h) == 0);
    CHECK(bh_pwm_virtual_get_output(&v, 0u, &level) == 0 && !level);

    /* Release drives the configured safe output state explicitly. */
    cfg = cfg_ticks(1000u, 500u, true);
    cfg.flags |= BH_PWM_CFG_SAFE_HIGH;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0);
    CHECK(bh_pwm_channel_release(&h) == 0);
    CHECK(bh_pwm_virtual_get_output(&v, 0u, &level) == 0 && level);
}

/* 26. Virtual waveform verification and simulated time. */
static void test_virtual_waveform(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg;
    bool level = false;
    uint32_t phase;
    uint32_t high_count;
    reset_all();
    CHECK(make_pwm(&v, 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id) == 0);
    CHECK(bh_pwm_channel_acquire(id, 0u, OWNER_A, &h) == 0);
    cfg = cfg_ticks(1000u, 250u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0);
    high_count = 0u;
    for (phase = 0u; phase < 1000u; phase++) {
        CHECK(bh_pwm_virtual_sample(&v, 0u, phase, &level) == 0);
        CHECK(level == (phase < 250u));
        if (level) high_count++;
    }
    CHECK(high_count == 250u);
    /* Simulated time advancement without sleeps. */
    CHECK(bh_pwm_virtual_advance(&v, 100u) == 0);
    CHECK(bh_pwm_virtual_get_output(&v, 0u, &level) == 0 && level);
    CHECK(bh_pwm_virtual_advance(&v, 150u) == 0);
    CHECK(bh_pwm_virtual_get_output(&v, 0u, &level) == 0 && !level);
    CHECK(bh_pwm_virtual_advance(&v, 750u) == 0); /* wraps to phase 0 */
    CHECK(bh_pwm_virtual_get_output(&v, 0u, &level) == 0 && level);

    /* 50% and 75% integrity. */
    cfg = cfg_permille(1000u, 500u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0);
    high_count = 0u;
    for (phase = 0u; phase < 1000u; phase++) {
        CHECK(bh_pwm_virtual_sample(&v, 0u, phase, &level) == 0);
        if (level) high_count++;
    }
    CHECK(high_count == 500u);
    cfg = cfg_permille(1000u, 750u, true);
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0);
    high_count = 0u;
    for (phase = 0u; phase < 1000u; phase++) {
        CHECK(bh_pwm_virtual_sample(&v, 0u, phase, &level) == 0);
        if (level) high_count++;
    }
    CHECK(high_count == 750u);

    /* Active-low waveform is the electrical inverse when enabled. */
    cfg = cfg_ticks(1000u, 500u, true);
    cfg.polarity = (uint8_t)BH_PWM_POLARITY_ACTIVE_LOW;
    CHECK(bh_pwm_channel_configure(&h, &cfg, NULL) == 0);
    CHECK(bh_pwm_virtual_sample(&v, 0u, 0u, &level) == 0 && !level);
    CHECK(bh_pwm_virtual_sample(&v, 0u, 499u, &level) == 0 && !level);
    CHECK(bh_pwm_virtual_sample(&v, 0u, 500u, &level) == 0 && level);
    CHECK(bh_pwm_virtual_sample(&v, 0u, 999u, &level) == 0 && level);
    CHECK(bh_pwm_virtual_sample(&v, 0u, 1500u, &level) == 0 && level); /* mod period */
    CHECK(bh_pwm_channel_release(&h) == 0);
}

/* 27 additional. Invalid registration descriptors fail closed. */
static void test_invalid_descriptors(void) {
    bh_pwm_controller_ops_t ops;
    bh_pwm_controller_desc_t desc;
    bh_pwm_controller_id_t id = 0u;
    reset_all();
    ops.set_period = NULL;
    ops.set_duty = NULL;
    ops.set_polarity = NULL;
    ops.enable = NULL;
    ops.disable = NULL;
    ops.set_deadtime = NULL;
    ops.synchronize = NULL;
    ops.get_fault = NULL;
    ops.emergency_stop = NULL;
    desc.name = "bad";
    desc.ctx = NULL;
    desc.ops = &ops;
    desc.num_channels = 2u;
    desc.source_clock_hz = DEF_CLOCK;
    desc.counter_width_bits = DEF_WIDTH;
    desc.min_period_ticks = 0u;
    desc.max_period_ticks = 0u;
    desc.clock_divisor_mask = DEF_MASK;
    desc.capabilities = BH_PWM_CAP_ACTIVE_HIGH;
    desc.timer_group = NULL;
    desc.channel_capabilities = NULL;
    desc.pinmaps = NULL;
    CHECK(bh_pwm_controller_register(&desc, &id) == -SYS_EINVAL);
    CHECK(bh_pwm_controller_register(NULL, &id) == -SYS_EINVAL);
}

/* 28. Resource exhaustion and slot reuse. */
static void test_resource_exhaustion(void) {
    bh_pwm_virtual_t vs[BH_PWM_MAX_CONTROLLERS];
    bh_pwm_virtual_t extra;
    bh_pwm_controller_id_t ids[BH_PWM_MAX_CONTROLLERS];
    bh_pwm_controller_id_t extra_id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_handle_t hs[BH_PWM_MAX_CHANNELS_PER_CONTROLLER];
    bh_pwm_virtual_config_t vcfg;
    uint32_t i;
    bool avail = false;
    reset_all();

    /* Fill every channel of one controller, then reuse one released channel. */
    vcfg.num_channels = BH_PWM_MAX_CHANNELS_PER_CONTROLLER;
    vcfg.source_clock_hz = DEF_CLOCK;
    vcfg.counter_width_bits = DEF_WIDTH;
    vcfg.min_period_ticks = 0u;
    vcfg.max_period_ticks = 0u;
    vcfg.clock_divisor_mask = DEF_MASK;
    vcfg.capabilities = 0u;
    vcfg.timer_group = NULL;
    vcfg.channel_capabilities = NULL;
    vcfg.pinmaps = NULL;
    CHECK(bh_pwm_virtual_init(&extra, &vcfg) == 0);
    CHECK(bh_pwm_virtual_register(&extra, &extra_id) == 0);
    for (i = 0u; i < BH_PWM_MAX_CHANNELS_PER_CONTROLLER; i++) {
        CHECK(bh_pwm_channel_acquire(extra_id, i, OWNER_A, &hs[i]) == 0);
    }
    CHECK(bh_pwm_channel_is_available(extra_id, 0u, &avail) == 0 && !avail);
    CHECK(bh_pwm_channel_acquire(extra_id, 0u, OWNER_B, &h) == -SYS_EBUSY);
    CHECK(bh_pwm_channel_release(&hs[0]) == 0);
    CHECK(bh_pwm_channel_acquire(extra_id, 0u, OWNER_B, &h) == 0);
    CHECK(bh_pwm_channel_release(&h) == 0);
    for (i = 1u; i < BH_PWM_MAX_CHANNELS_PER_CONTROLLER; i++) {
        CHECK(bh_pwm_channel_release(&hs[i]) == 0);
    }
    CHECK(bh_pwm_virtual_unregister(&extra) == 0);

    /* Controller registry exhaustion and slot reuse after removal. */
    reset_all();
    for (i = 0u; i < BH_PWM_MAX_CONTROLLERS; i++) {
        CHECK(make_pwm(&vs[i], 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &ids[i]) == 0);
    }
    CHECK(make_pwm(&extra, 2u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &extra_id) != 0);
    CHECK(bh_pwm_virtual_unregister(&vs[0]) == 0);
    CHECK(bh_pwm_virtual_register(&extra, &extra_id) == 0);
    CHECK(bh_pwm_virtual_unregister(&extra) == 0);
    for (i = 1u; i < BH_PWM_MAX_CONTROLLERS; i++) {
        CHECK(bh_pwm_virtual_unregister(&vs[i]) == 0);
    }
}

/* 29. 100,000 deterministic channel configuration and lifecycle operations. */
static void test_stress(void) {
    bh_pwm_virtual_t v1;
    bh_pwm_virtual_t v2;
    bh_pwm_controller_id_t id1 = 0u;
    bh_pwm_controller_id_t id2 = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg;
    bh_pwm_config_t out;
    bh_pwm_apply_result_t res;
    uint32_t i;
    uint32_t iterations = 100000u;
    reset_all();
    CHECK(make_pwm(&v1, 4u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id1) == 0);
    CHECK(make_pwm(&v2, 4u, DEF_CLOCK, DEF_WIDTH, DEF_MASK, 0u, &id2) == 0);
    for (i = 0u; i < iterations; i++) {
        bh_pwm_controller_id_t cid = (i & 1u) ? id2 : id1;
        uint32_t ch = i % 4u;
        bh_pwm_owner_t owner = 0x80u + (i & 7u);
        uint32_t period = 500u + (i % 500u);
        uint32_t duty = i % (period + 1u);
        if (bh_pwm_channel_acquire(cid, ch, owner, &h) != 0) { CHECK(0); break; }
        cfg = cfg_permille(period, i % 1001u, true);
        if (bh_pwm_channel_configure(&h, &cfg, &res) != 0) { CHECK(0); break; }
        if (res.period_ticks != period) { CHECK(0); break; }
        if (bh_pwm_channel_set_duty_ticks(&h, duty, &res) != 0) { CHECK(0); break; }
        if (bh_pwm_channel_get_config(&h, &out) != 0) { CHECK(0); break; }
        if (out.period_ticks != period || out.duty_ticks != duty) { CHECK(0); break; }
        if (bh_pwm_channel_disable(&h) != 0) { CHECK(0); break; }
        if (bh_pwm_channel_release(&h) != 0) { CHECK(0); break; }
    }
}

/* Footprint report (not a pass/fail test; prints static memory figures). */
static void print_footprint(void) {
    uint32_t total = 0u;
    uint32_t per_ctrl = 0u;
    uint32_t per_ch = 0u;
    CHECK(bh_pwm_core_get_footprint(&total, &per_ctrl, &per_ch) == 0);
    printf("PWM footprint (default config):\n");
    printf("  controllers: max=%u, slot=%u bytes\n",
           (unsigned)BH_PWM_MAX_CONTROLLERS, (unsigned)per_ctrl);
    printf("  channels: max_per_controller=%u, record=%u bytes\n",
           (unsigned)BH_PWM_MAX_CHANNELS_PER_CONTROLLER, (unsigned)per_ch);
    printf("  pwm core static total: %u bytes\n", (unsigned)total);
    printf("  virtual controller struct: %u bytes\n",
           (unsigned)sizeof(bh_pwm_virtual_t));
}

int main(void) {
    test_controller_registration();
    test_multiple_controllers();
    test_channel_acquire_release();
    test_duplicate_claim();
    test_wrong_owner();
    test_stale_handle();
    test_invalid_controller();
    test_invalid_channel();
    test_zero_period();
    test_invalid_duty();
    test_zero_duty();
    test_full_duty();
    test_frequency_calc();
    test_overflow_underflow();
    test_clock_divisors();
    test_counter_width_limits();
    test_unsupported_features();
    test_shared_timer_conflict();
    test_independent_channels();
    test_enable_disable();
    test_active_updates();
    test_failure_rollback();
    test_pinmux_conflict();
    test_controller_removal();
    test_safe_state();
    test_virtual_waveform();
    test_invalid_descriptors();
    test_resource_exhaustion();
    test_stress();
    print_footprint();
    if (g_failures != 0) {
        fprintf(stderr, "PWM framework tests FAILED: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("PWM framework tests PASSED\n");
    return 0;
}
