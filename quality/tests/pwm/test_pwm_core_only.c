/* Feature-disabled build check: PWM core alone (no pinctrl, no virtual
 * backend) must compile and link with BH_PWM_NO_PINCTRL. */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "../../../core/drivers/bus/gpio/pwm_core.h"
#include "bharat/uapi/sys_errno.h"

typedef struct {
    uint32_t period;
    uint32_t duty;
    uint32_t enabled;
    uint32_t safe_raw;
    uint32_t calls;
} stub_ctx_t;

static int stub_set_period(void *ctx, uint32_t ch, uint32_t period) {
    stub_ctx_t *s = (stub_ctx_t *)ctx;
    (void)ch;
    s->calls++;
    s->period = period;
    return 0;
}
static int stub_set_duty(void *ctx, uint32_t ch, uint32_t duty) {
    stub_ctx_t *s = (stub_ctx_t *)ctx;
    (void)ch;
    s->calls++;
    s->duty = duty;
    return 0;
}
static int stub_enable(void *ctx, uint32_t ch) {
    stub_ctx_t *s = (stub_ctx_t *)ctx;
    (void)ch;
    s->calls++;
    s->enabled = 1u;
    return 0;
}
static int stub_disable(void *ctx, uint32_t ch, uint32_t safe_raw) {
    stub_ctx_t *s = (stub_ctx_t *)ctx;
    (void)ch;
    s->calls++;
    s->enabled = 0u;
    s->safe_raw = safe_raw;
    return 0;
}

int main(void) {
    stub_ctx_t ctx = {0u, 0u, 0u, 0u, 0u};
    bh_pwm_controller_ops_t ops = {
        .set_period = stub_set_period,
        .set_duty = stub_set_duty,
        .set_polarity = NULL,
        .enable = stub_enable,
        .disable = stub_disable,
        .set_deadtime = NULL,
        .synchronize = NULL,
        .get_fault = NULL,
        .emergency_stop = NULL
    };
    bh_pwm_controller_desc_t desc = {
        .name = "stub-pwm",
        .ctx = &ctx,
        .ops = &ops,
        .num_channels = 2u,
        .source_clock_hz = 1000000u,
        .counter_width_bits = 16u,
        .min_period_ticks = 1u,
        .max_period_ticks = 65535u,
        .clock_divisor_mask = 0x1u,
        .capabilities = BH_PWM_CAP_ACTIVE_HIGH | BH_PWM_CAP_SAFE_DISABLE,
        .timer_group = NULL,
        .channel_capabilities = NULL,
        .pinmaps = NULL
    };
    bh_pwm_controller_id_t id = 0u;
    bh_pwm_handle_t h;
    bh_pwm_config_t cfg = {0};
    bh_pwm_apply_result_t res;
    bh_pwm_config_t out;
    bool enabled = false;
    (void)bh_pwm_core_reset();
    if (bh_pwm_controller_register(&desc, &id) != 0) return 1;
    if (bh_pwm_channel_acquire(id, 1u, 0x55u, &h) != 0) return 1;
    cfg.flags = BH_PWM_CFG_PERIOD_TICKS | BH_PWM_CFG_DUTY_TICKS | BH_PWM_CFG_ENABLE;
    cfg.period_ticks = 1000u;
    cfg.duty_ticks = 250u;
    if (bh_pwm_channel_configure(&h, &cfg, &res) != 0) return 1;
    if (ctx.period != 1000u || ctx.duty != 250u || ctx.enabled != 1u) return 1;
    if (bh_pwm_channel_set_duty_ticks(&h, 500u, &res) != 0) return 1;
    if (ctx.duty != 500u) return 1;
    if (bh_pwm_channel_get_config(&h, &out) != 0 || out.duty_ticks != 500u) return 1;
    if (bh_pwm_channel_disable(&h) != 0) return 1;
    if (bh_pwm_channel_get_status(&h, &enabled, NULL) != 0 || enabled) return 1;
    if (bh_pwm_channel_release(&h) != 0) return 1;
    if (bh_pwm_controller_unregister(id) != 0) return 1;
    printf("PWM core-only build PASSED\n");
    return 0;
}
