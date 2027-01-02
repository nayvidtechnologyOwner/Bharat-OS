/*
 * Host demonstrations for BH-PWM-P1-001A.
 * Simulated actuators only. These demos do not qualify physical hardware
 * timing, motor control or automotive safety.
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

#define OWNER_LED 0x11u
#define OWNER_FAN 0x22u
#define OWNER_MOTOR_A 0x33u
#define OWNER_MOTOR_B 0x44u
#define OWNER_ACTUATOR 0x55u
#define OWNER_GPIO 0x66u
#define OWNER_PWM 0x77u

static void reset_all(void) {
    (void)bh_pwm_core_reset();
    (void)bh_gpio_core_reset();
    (void)bh_gpio_event_reset();
    (void)bh_gpio_debounce_reset_all();
    (void)bh_pinctrl_reset();
}

static int make_pwm(bh_pwm_virtual_t *v, uint32_t channels, uint32_t clock_hz,
                    uint32_t width, uint32_t mask,
                    const bh_pwm_pinmap_t *pinmaps,
                    bh_pwm_controller_id_t *id) {
    bh_pwm_virtual_config_t cfg;
    cfg.num_channels = channels;
    cfg.source_clock_hz = clock_hz;
    cfg.counter_width_bits = width;
    cfg.min_period_ticks = 0u;
    cfg.max_period_ticks = 0u;
    cfg.clock_divisor_mask = mask;
    cfg.capabilities = 0u;
    cfg.timer_group = NULL;
    cfg.channel_capabilities = NULL;
    cfg.pinmaps = pinmaps;
    if (bh_pwm_virtual_init(v, &cfg) != 0) return -1;
    if (bh_pwm_virtual_register(v, id) != 0) return -1;
    return 0;
}

static bh_pwm_config_t cfg_permille(uint32_t period, uint32_t permille, bool enable) {
    bh_pwm_config_t c = {0};
    c.flags = BH_PWM_CFG_PERIOD_TICKS | BH_PWM_CFG_DUTY_PERMILLE |
              (enable ? BH_PWM_CFG_ENABLE : 0u);
    c.period_ticks = period;
    c.duty_permille = permille;
    return c;
}

static uint32_t count_high_phases(const bh_pwm_virtual_t *v, uint32_t ch,
                                  uint32_t period) {
    uint32_t phase;
    uint32_t high = 0u;
    bool level = false;
    for (phase = 0u; phase < period; phase++) {
        if (bh_pwm_virtual_sample(v, ch, phase, &level) == 0 && level) high++;
    }
    return high;
}

/* 1. LED brightness control using PWM. */
static int demo_led_brightness(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg;
    bh_pwm_apply_result_t res;
    uint32_t levels[5] = {0u, 250u, 500u, 750u, 1000u};
    uint32_t i;
    reset_all();
    if (make_pwm(&v, 1u, 1000000u, 16u, 0x1u, NULL, &id) != 0) return 1;
    if (bh_pwm_channel_acquire(id, 0u, OWNER_LED, &h) != 0) return 1;
    for (i = 0u; i < 5u; i++) {
        cfg = cfg_permille(1000u, levels[i], true);
        if (bh_pwm_channel_configure(&h, &cfg, &res) != 0) return 1;
        printf("[demo1] LED brightness=%u permille period=%u duty=%u ticks high=%u/1000\n",
               (unsigned)levels[i], (unsigned)res.period_ticks,
               (unsigned)res.duty_ticks,
               (unsigned)count_high_phases(&v, 0u, 1000u));
    }
    if (bh_pwm_channel_release(&h) != 0) return 1;
    if (bh_pwm_virtual_unregister(&v) != 0) return 1;
    return 0;
}

/* 2. Virtual fan-speed control with frequency-based configuration. */
static int demo_fan_speed(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg = {0};
    bh_pwm_apply_result_t res;
    uint32_t speeds[3] = {200u, 500u, 800u};
    uint32_t period;
    uint32_t duty;
    bool enabled = false;
    uint32_t i;
    reset_all();
    if (make_pwm(&v, 1u, 1000000u, 16u, 0x1u, NULL, &id) != 0) return 1;
    if (bh_pwm_channel_acquire(id, 0u, OWNER_FAN, &h) != 0) return 1;
    cfg.flags = BH_PWM_CFG_PERIOD_FREQ | BH_PWM_CFG_DUTY_PERMILLE |
                BH_PWM_CFG_ENABLE;
    cfg.frequency_hz = 25000u; /* 1 MHz / 25 kHz = 40 ticks */
    for (i = 0u; i < 3u; i++) {
        cfg.duty_permille = speeds[i];
        if (bh_pwm_channel_configure(&h, &cfg, &res) != 0) return 1;
        if (bh_pwm_virtual_get_timing(&v, 0u, &period, &duty, &enabled) != 0) return 1;
        printf("[demo2] fan speed=%u permille period=%u duty=%u enabled=%d\n",
               (unsigned)speeds[i], (unsigned)period, (unsigned)duty,
               enabled ? 1 : 0);
    }
    if (bh_pwm_channel_disable(&h) != 0) return 1;
    if (bh_pwm_virtual_get_timing(&v, 0u, NULL, NULL, &enabled) != 0) return 1;
    printf("[demo2] fan output disabled, enabled=%d\n", enabled ? 1 : 0);
    if (bh_pwm_channel_release(&h) != 0) return 1;
    if (bh_pwm_virtual_unregister(&v) != 0) return 1;
    return 0;
}

/* 3. Two independently controlled PWM outputs. */
static int demo_two_outputs(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h0;
    bh_pwm_handle_t h1;
    bh_pwm_config_t cfg;
    bh_pwm_apply_result_t res0;
    bh_pwm_apply_result_t res1;
    reset_all();
    if (make_pwm(&v, 2u, 1000000u, 16u, 0x1u, NULL, &id) != 0) return 1;
    if (bh_pwm_channel_acquire(id, 0u, OWNER_MOTOR_A, &h0) != 0) return 1;
    if (bh_pwm_channel_acquire(id, 1u, OWNER_MOTOR_B, &h1) != 0) return 1;
    cfg = cfg_permille(1000u, 250u, true); /* 1 kHz, 25% */
    if (bh_pwm_channel_configure(&h0, &cfg, &res0) != 0) return 1;
    cfg = cfg_permille(500u, 750u, true);  /* 2 kHz, 75% */
    if (bh_pwm_channel_configure(&h1, &cfg, &res1) != 0) return 1;
    printf("[demo3] output0 period=%u duty=%u high=%u\n",
           (unsigned)res0.period_ticks, (unsigned)res0.duty_ticks,
           (unsigned)count_high_phases(&v, 0u, res0.period_ticks));
    printf("[demo3] output1 period=%u duty=%u high=%u\n",
           (unsigned)res1.period_ticks, (unsigned)res1.duty_ticks,
           (unsigned)count_high_phases(&v, 1u, res1.period_ticks));
    if (bh_pwm_channel_release(&h0) != 0) return 1;
    if (bh_pwm_channel_release(&h1) != 0) return 1;
    if (bh_pwm_virtual_unregister(&v) != 0) return 1;
    return 0;
}

/* 4. Safe simulated actuator shutdown and normalized motor output mapping. */
static int demo_safe_shutdown(void) {
    bh_pwm_virtual_t v;
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg;
    bh_pwm_apply_result_t res;
    bool level = true;
    uint32_t fault = 0u;
    int32_t normalized_outputs[4] = {-750, 0, 500, 1000};
    uint32_t i;
    reset_all();
    if (make_pwm(&v, 1u, 1000000u, 16u, 0x1u, NULL, &id) != 0) return 1;
    if (bh_pwm_channel_acquire(id, 0u, OWNER_ACTUATOR, &h) != 0) return 1;
    cfg = cfg_permille(1000u, 600u, true);
    cfg.flags |= BH_PWM_CFG_SAFE_HIGH;
    if (bh_pwm_channel_configure(&h, &cfg, &res) != 0) return 1;
    printf("[demo4] simulated actuator running at duty=%u\n",
           (unsigned)res.duty_ticks);
    /* Map a normalized motor-control value in [-1000, 1000] to duty permille.
     * This is an integer host mapping only; no physical motor is driven. */
    for (i = 0u; i < 4u; i++) {
        int32_t out = normalized_outputs[i];
        uint32_t magnitude = (uint32_t)(out < 0 ? -out : out);
        uint32_t permille = magnitude > 1000u ? 1000u : magnitude;
        cfg = cfg_permille(1000u, permille, permille > 0u);
        if (bh_pwm_channel_configure(&h, &cfg, &res) != 0) return 1;
        printf("[demo4] normalized=%d -> duty_permille=%u duty_ticks=%u\n",
               (int)out, (unsigned)permille, (unsigned)res.duty_ticks);
    }
    /* Simulated shutdown: drive the configured safe output state. */
    cfg = cfg_permille(1000u, 600u, true);
    cfg.flags |= BH_PWM_CFG_SAFE_HIGH;
    if (bh_pwm_channel_configure(&h, &cfg, &res) != 0) return 1;
    if (bh_pwm_channel_disable(&h) != 0) return 1;
    if (bh_pwm_virtual_get_output(&v, 0u, &level) != 0) return 1;
    if (bh_pwm_channel_get_fault(&h, &fault) != 0) return 1;
    printf("[demo4] simulated actuator shutdown safe_raw=%d fault=0x%x\n",
           level ? 1 : 0, (unsigned)fault);
    if (!level) return 1;
    if (bh_pwm_channel_release(&h) != 0) return 1;
    if (bh_pwm_virtual_unregister(&v) != 0) return 1;
    return 0;
}

/* 5. GPIO/PWM pin ownership conflict handling. */
static int demo_pin_conflict(void) {
    bh_gpio_virtual_t gv;
    bh_gpio_virtual_config_t gcfg;
    bh_gpio_controller_id_t gid = 0u;
    bh_pinctrl_desc_t pdesc;
    bh_pinctrl_id_t pid = 0u;
    bh_gpio_handle_t gh;
    bh_pwm_virtual_t pv;
    bh_pwm_controller_id_t pwm_id = 0u;
    bh_pwm_handle_t ph;
    bh_pwm_pinmap_t map;
    bh_pinmux_config_t safe;
    int rc;
    reset_all();
    gcfg.num_pins = 2u;
    gcfg.capabilities = 0u;
    gcfg.initial_input_mask = 0u;
    gcfg.initial_output_mask = 0u;
    if (bh_gpio_virtual_init(&gv, &gcfg) != 0) return 1;
    if (bh_gpio_virtual_register(&gv, &gid) != 0) return 1;
    pdesc.name = "virtual-pinctrl";
    pdesc.ctx = &gv;
    pdesc.ops = &bh_gpio_virtual_pinctrl_ops;
    pdesc.num_pins = 2u;
    pdesc.num_functions = 4u;
    pdesc.capabilities = 0u;
    pdesc.gpio_controller_id = gid;
    if (bh_pinctrl_controller_register(&pdesc, &pid) != 0) return 1;
    safe = bh_pinmux_safe_default();
    map.pinctrl_id = pid;
    map.pin = 0u;
    map.function = 2u;
    map.electrical = safe.electrical;
    if (make_pwm(&pv, 1u, 1000000u, 16u, 0x1u, &map, &pwm_id) != 0) return 1;

    if (bh_gpio_pin_acquire(gid, 0u, OWNER_GPIO, NULL, &gh) != 0) return 1;
    rc = bh_pwm_channel_acquire(pwm_id, 0u, OWNER_PWM, &ph);
    printf("[demo5] PWM acquire while GPIO owns pin -> rc=%d (expected %d)\n",
           rc, -SYS_EBUSY);
    if (rc != -SYS_EBUSY) return 1;
    if (bh_gpio_pin_release(&gh) != 0) return 1;
    if (bh_pwm_channel_acquire(pwm_id, 0u, OWNER_PWM, &ph) != 0) return 1;
    rc = bh_gpio_pin_acquire(gid, 0u, OWNER_GPIO, NULL, &gh);
    printf("[demo5] GPIO acquire while PWM owns pin -> rc=%d (expected %d)\n",
           rc, -SYS_EBUSY);
    if (rc != -SYS_EBUSY) return 1;
    if (bh_pwm_channel_release(&ph) != 0) return 1;
    if (bh_gpio_pin_acquire(gid, 0u, OWNER_GPIO, NULL, &gh) != 0) return 1;
    printf("[demo5] pin released back to GPIO ownership\n");
    if (bh_gpio_pin_release(&gh) != 0) return 1;
    if (bh_pwm_virtual_unregister(&pv) != 0) return 1;
    return 0;
}

int main(void) {
    if (demo_led_brightness() != 0) return 1;
    if (demo_fan_speed() != 0) return 1;
    if (demo_two_outputs() != 0) return 1;
    if (demo_safe_shutdown() != 0) return 1;
    if (demo_pin_conflict() != 0) return 1;
    printf("[demo] simulated actuators only; no physical hardware qualification\n");
    printf("PWM_DEMOS_PASS\n");
    return 0;
}
