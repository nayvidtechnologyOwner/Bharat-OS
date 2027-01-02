#include "pwm_virtual.h"
#include "bharat/uapi/sys_errno.h"
#include <stddef.h>

#define BH_PWM_VIRTUAL_DEFAULT_CAPS ( \
    BH_PWM_CAP_SYNC_UPDATE | BH_PWM_CAP_HW_FAULT | BH_PWM_CAP_SAFE_DISABLE | \
    BH_PWM_CAP_ACTIVE_HIGH | BH_PWM_CAP_ACTIVE_LOW | BH_PWM_CAP_PERIOD_UPDATE | \
    BH_PWM_CAP_COMPLEMENTARY | BH_PWM_CAP_DEADTIME | BH_PWM_CAP_ONE_SHOT | \
    BH_PWM_CAP_EMERGENCY_STOP)

static bool vch_valid(const bh_pwm_virtual_t *v, uint32_t ch) {
    return v != NULL && ch < v->cfg.num_channels && ch < BH_PWM_VIRTUAL_MAX_CHANNELS;
}

static bool bit_set(uint32_t mask, uint32_t bit) {
    return (mask & (1u << bit)) != 0u;
}

/* Bounded 32-bit modulo without a division operator or runtime helper. */
static uint32_t v_mod_u32(uint32_t num, uint32_t den) {
    uint32_t rem = 0u;
    int bit;
    if (den == 0u) return 0u;
    for (bit = 31; bit >= 0; bit--) {
        uint32_t bitval = (num >> (uint32_t)bit) & 1u;
        uint32_t doubled = rem << 1;
        uint32_t carry = (rem & 0x80000000u) ? 1u : 0u;
        /* Compare the 33-bit value (carry, doubled) against den. */
        if (carry != 0u) {
            /* value >= 2^32 > den for any 32-bit den. */
            rem = (doubled | bitval) - den;
        } else {
            rem = doubled | bitval;
            if (rem >= den) rem -= den;
        }
    }
    return rem;
}

static uint32_t compute_raw(const bh_pwm_virtual_t *v, uint32_t ch) {
    const bh_pwm_virtual_channel_t *c = &v->ch[ch];
    uint32_t logical;
    if (!c->enabled) return c->safe_raw;
    if (c->period_ticks == 0u) return c->safe_raw;
    if (c->duty_ticks == 0u) {
        logical = 0u;
    } else if (c->duty_ticks >= c->period_ticks) {
        logical = 1u;
    } else {
        uint32_t phase = v_mod_u32(v->now_ticks, c->period_ticks);
        logical = (phase < c->duty_ticks) ? 1u : 0u;
    }
    if (c->polarity == (uint8_t)BH_PWM_POLARITY_ACTIVE_LOW) logical ^= 1u;
    return logical;
}

static uint32_t raw_for_phase(const bh_pwm_virtual_t *v, uint32_t ch,
                              uint32_t phase_ticks) {
    const bh_pwm_virtual_channel_t *c = &v->ch[ch];
    uint32_t logical;
    if (!c->enabled) return c->safe_raw;
    if (c->period_ticks == 0u) return c->safe_raw;
    if (c->duty_ticks == 0u) {
        logical = 0u;
    } else if (c->duty_ticks >= c->period_ticks) {
        logical = 1u;
    } else {
        uint32_t phase = v_mod_u32(phase_ticks, c->period_ticks);
        logical = (phase < c->duty_ticks) ? 1u : 0u;
    }
    if (c->polarity == (uint8_t)BH_PWM_POLARITY_ACTIVE_LOW) logical ^= 1u;
    return logical;
}

static void refresh_channel(bh_pwm_virtual_t *v, uint32_t ch) {
    v->ch[ch].raw_output = compute_raw(v, ch);
}

static int v_set_period(void *ctx, uint32_t ch, uint32_t period_ticks) {
    bh_pwm_virtual_t *v = (bh_pwm_virtual_t *)ctx;
    if (!vch_valid(v, ch)) return -SYS_EINVAL;
    v->backend_calls++;
    v->period_calls++;
    v->ch[ch].period_calls++;
    if (v->disappeared) return -SYS_ENODEV;
    if (bit_set(v->fail_period_mask, ch)) return -SYS_EIO;
    if (bit_set(v->fail_period_once_mask, ch)) {
        v->fail_period_once_mask &= ~(1u << ch);
        return -SYS_EIO;
    }
    v->ch[ch].period_ticks = period_ticks;
    refresh_channel(v, ch);
    return 0;
}

static int v_set_duty(void *ctx, uint32_t ch, uint32_t duty_ticks) {
    bh_pwm_virtual_t *v = (bh_pwm_virtual_t *)ctx;
    if (!vch_valid(v, ch)) return -SYS_EINVAL;
    v->backend_calls++;
    v->duty_calls++;
    v->ch[ch].duty_calls++;
    if (v->disappeared) return -SYS_ENODEV;
    if (bit_set(v->fail_duty_mask, ch)) return -SYS_EIO;
    if (bit_set(v->fail_duty_once_mask, ch)) {
        v->fail_duty_once_mask &= ~(1u << ch);
        return -SYS_EIO;
    }
    v->ch[ch].duty_ticks = duty_ticks;
    refresh_channel(v, ch);
    return 0;
}

static int v_set_polarity(void *ctx, uint32_t ch, uint8_t polarity) {
    bh_pwm_virtual_t *v = (bh_pwm_virtual_t *)ctx;
    if (!vch_valid(v, ch)) return -SYS_EINVAL;
    v->backend_calls++;
    v->polarity_calls++;
    v->ch[ch].polarity_calls++;
    if (v->disappeared) return -SYS_ENODEV;
    if (bit_set(v->fail_polarity_mask, ch)) return -SYS_EIO;
    v->ch[ch].polarity = polarity;
    refresh_channel(v, ch);
    return 0;
}

static int v_enable(void *ctx, uint32_t ch) {
    bh_pwm_virtual_t *v = (bh_pwm_virtual_t *)ctx;
    if (!vch_valid(v, ch)) return -SYS_EINVAL;
    v->backend_calls++;
    v->enable_calls++;
    v->ch[ch].enable_calls++;
    if (v->disappeared) return -SYS_ENODEV;
    if (bit_set(v->fail_enable_mask, ch)) return -SYS_EIO;
    if (bit_set(v->fail_enable_once_mask, ch)) {
        v->fail_enable_once_mask &= ~(1u << ch);
        return -SYS_EIO;
    }
    v->ch[ch].enabled = 1u;
    refresh_channel(v, ch);
    return 0;
}

static int v_disable(void *ctx, uint32_t ch, uint32_t safe_raw) {
    bh_pwm_virtual_t *v = (bh_pwm_virtual_t *)ctx;
    if (!vch_valid(v, ch)) return -SYS_EINVAL;
    v->backend_calls++;
    v->disable_calls++;
    v->ch[ch].disable_calls++;
    if (v->disappeared) return -SYS_ENODEV;
    if (bit_set(v->fail_disable_mask, ch)) return -SYS_EIO;
    if (bit_set(v->fail_disable_once_mask, ch)) {
        v->fail_disable_once_mask &= ~(1u << ch);
        return -SYS_EIO;
    }
    v->ch[ch].safe_raw = (uint8_t)(safe_raw != 0u ? 1u : 0u);
    v->ch[ch].enabled = 0u;
    refresh_channel(v, ch);
    return 0;
}

static int v_set_deadtime(void *ctx, uint32_t ch, uint32_t deadtime_ticks) {
    bh_pwm_virtual_t *v = (bh_pwm_virtual_t *)ctx;
    if (!vch_valid(v, ch)) return -SYS_EINVAL;
    v->backend_calls++;
    v->deadtime_calls++;
    v->ch[ch].deadtime_calls++;
    if (v->disappeared) return -SYS_ENODEV;
    v->ch[ch].deadtime_ticks = deadtime_ticks;
    return 0;
}

static int v_synchronize(void *ctx, uint32_t channel_mask) {
    bh_pwm_virtual_t *v = (bh_pwm_virtual_t *)ctx;
    uint32_t ch;
    if (!v) return -SYS_EINVAL;
    v->backend_calls++;
    v->sync_calls++;
    if (v->disappeared) return -SYS_ENODEV;
    for (ch = 0u; ch < v->cfg.num_channels; ch++) {
        if (bit_set(channel_mask, ch)) refresh_channel(v, ch);
    }
    return 0;
}

static int v_get_fault(void *ctx, uint32_t ch, uint32_t *out_fault) {
    bh_pwm_virtual_t *v = (bh_pwm_virtual_t *)ctx;
    if (!vch_valid(v, ch) || !out_fault) return -SYS_EINVAL;
    if (v->disappeared) return -SYS_ENODEV;
    *out_fault = v->ch[ch].fault_mask;
    if (bit_set(v->channel_fault_mask, ch)) *out_fault |= BH_PWM_FAULT_HW;
    return 0;
}

static int v_emergency_stop(void *ctx, uint32_t ch) {
    bh_pwm_virtual_t *v = (bh_pwm_virtual_t *)ctx;
    if (!vch_valid(v, ch)) return -SYS_EINVAL;
    v->backend_calls++;
    v->emergency_calls++;
    if (v->disappeared) return -SYS_ENODEV;
    v->ch[ch].enabled = 0u;
    v->ch[ch].fault_mask |= BH_PWM_FAULT_EMERGENCY_STOP;
    refresh_channel(v, ch);
    return 0;
}

static const bh_pwm_controller_ops_t g_virtual_pwm_ops = {
    .set_period = v_set_period,
    .set_duty = v_set_duty,
    .set_polarity = v_set_polarity,
    .enable = v_enable,
    .disable = v_disable,
    .set_deadtime = v_set_deadtime,
    .synchronize = v_synchronize,
    .get_fault = v_get_fault,
    .emergency_stop = v_emergency_stop
};

int bh_pwm_virtual_init(bh_pwm_virtual_t *v, const bh_pwm_virtual_config_t *cfg) {
    uint32_t i;
    if (!v || !cfg) return -SYS_EINVAL;
    if (cfg->num_channels == 0u || cfg->num_channels > BH_PWM_VIRTUAL_MAX_CHANNELS) {
        return -SYS_EINVAL;
    }
    if (cfg->source_clock_hz == 0u) return -SYS_EINVAL;
    if (cfg->counter_width_bits == 0u || cfg->counter_width_bits > 32u) return -SYS_EINVAL;
    if (cfg->clock_divisor_mask == 0u) return -SYS_EINVAL;

    v->cfg.num_channels = cfg->num_channels;
    v->cfg.source_clock_hz = cfg->source_clock_hz;
    v->cfg.counter_width_bits = cfg->counter_width_bits;
    v->cfg.min_period_ticks = cfg->min_period_ticks;
    v->cfg.max_period_ticks = cfg->max_period_ticks;
    v->cfg.clock_divisor_mask = cfg->clock_divisor_mask;
    v->cfg.capabilities = (cfg->capabilities != 0u) ? cfg->capabilities
                                                    : BH_PWM_VIRTUAL_DEFAULT_CAPS;
    v->cfg.timer_group = NULL;
    v->cfg.channel_capabilities = NULL;
    v->cfg.pinmaps = NULL;
    v->controller_id = 0u;
    v->registered = false;
    v->disappeared = false;
    v->has_timer_group = (cfg->timer_group != NULL);
    v->has_pinmaps = (cfg->pinmaps != NULL);
    v->now_ticks = 0u;
    v->backend_calls = 0u;
    v->period_calls = 0u;
    v->duty_calls = 0u;
    v->enable_calls = 0u;
    v->disable_calls = 0u;
    v->sync_calls = 0u;
    v->polarity_calls = 0u;
    v->deadtime_calls = 0u;
    v->emergency_calls = 0u;
    v->fail_period_mask = 0u;
    v->fail_period_once_mask = 0u;
    v->fail_duty_mask = 0u;
    v->fail_duty_once_mask = 0u;
    v->fail_enable_mask = 0u;
    v->fail_enable_once_mask = 0u;
    v->fail_disable_mask = 0u;
    v->fail_disable_once_mask = 0u;
    v->fail_polarity_mask = 0u;
    v->channel_fault_mask = 0u;

    for (i = 0u; i < BH_PWM_VIRTUAL_MAX_CHANNELS; i++) {
        v->timer_group[i] = 0u;
        v->channel_caps[i] = v->cfg.capabilities;
        v->pinmaps[i].pinctrl_id = 0u;
        v->pinmaps[i].pin = 0u;
        v->pinmaps[i].function = 0u;
        v->pinmaps[i].electrical.pull = BH_GPIO_PULL_NONE;
        v->pinmaps[i].electrical.drive = BH_GPIO_DRIVE_DEFAULT;
        v->pinmaps[i].electrical.open_drain = false;
        v->pinmaps[i].electrical.active_low = false;
        v->ch[i].period_ticks = 0u;
        v->ch[i].duty_ticks = 0u;
        v->ch[i].deadtime_ticks = 0u;
        v->ch[i].fault_mask = 0u;
        v->ch[i].raw_output = 0u;
        v->ch[i].period_calls = 0u;
        v->ch[i].duty_calls = 0u;
        v->ch[i].enable_calls = 0u;
        v->ch[i].disable_calls = 0u;
        v->ch[i].polarity_calls = 0u;
        v->ch[i].deadtime_calls = 0u;
        v->ch[i].polarity = 0u;
        v->ch[i].safe_raw = 0u;
        v->ch[i].enabled = 0u;
        v->ch[i].pad = 0u;
    }
    for (i = 0u; i < cfg->num_channels; i++) {
        if (cfg->timer_group) {
            if (cfg->timer_group[i] >= cfg->num_channels) return -SYS_EINVAL;
            v->timer_group[i] = cfg->timer_group[i];
        } else {
            v->timer_group[i] = (uint8_t)i;
        }
        if (cfg->channel_capabilities) {
            v->channel_caps[i] = cfg->channel_capabilities[i];
        }
        if (cfg->pinmaps) {
            v->pinmaps[i].pinctrl_id = cfg->pinmaps[i].pinctrl_id;
            v->pinmaps[i].pin = cfg->pinmaps[i].pin;
            v->pinmaps[i].function = cfg->pinmaps[i].function;
            v->pinmaps[i].electrical.pull = cfg->pinmaps[i].electrical.pull;
            v->pinmaps[i].electrical.drive = cfg->pinmaps[i].electrical.drive;
            v->pinmaps[i].electrical.open_drain = cfg->pinmaps[i].electrical.open_drain;
            v->pinmaps[i].electrical.active_low = cfg->pinmaps[i].electrical.active_low;
        }
    }
    return 0;
}

int bh_pwm_virtual_register(bh_pwm_virtual_t *v,
                            bh_pwm_controller_id_t *out_controller_id) {
    bh_pwm_controller_desc_t desc;
    int rc;
    if (!v || v->cfg.num_channels == 0u) return -SYS_EINVAL;
    if (v->registered) return -SYS_EBUSY;
    desc.name = "pwm-virtual";
    desc.ctx = v;
    desc.ops = &g_virtual_pwm_ops;
    desc.num_channels = v->cfg.num_channels;
    desc.source_clock_hz = v->cfg.source_clock_hz;
    desc.counter_width_bits = v->cfg.counter_width_bits;
    desc.min_period_ticks = v->cfg.min_period_ticks;
    desc.max_period_ticks = v->cfg.max_period_ticks;
    desc.clock_divisor_mask = v->cfg.clock_divisor_mask;
    desc.capabilities = v->cfg.capabilities;
    desc.timer_group = v->has_timer_group ? v->timer_group : NULL;
    desc.channel_capabilities = v->channel_caps;
    desc.pinmaps = v->has_pinmaps ? v->pinmaps : NULL;
    rc = bh_pwm_controller_register(&desc, &v->controller_id);
    if (rc) return rc;
    v->registered = true;
    if (out_controller_id) *out_controller_id = v->controller_id;
    return 0;
}

int bh_pwm_virtual_unregister(bh_pwm_virtual_t *v) {
    int rc;
    if (!v || !v->registered) return -SYS_EINVAL;
    rc = bh_pwm_controller_unregister(v->controller_id);
    v->registered = false;
    v->controller_id = 0u;
    return rc;
}

int bh_pwm_virtual_advance(bh_pwm_virtual_t *v, uint32_t delta_ticks) {
    uint32_t ch;
    if (!v) return -SYS_EINVAL;
    v->now_ticks += delta_ticks;
    for (ch = 0u; ch < v->cfg.num_channels; ch++) refresh_channel(v, ch);
    return 0;
}

int bh_pwm_virtual_get_output(const bh_pwm_virtual_t *v, uint32_t ch,
                              bool *out_raw_high) {
    if (!vch_valid(v, ch) || !out_raw_high) return -SYS_EINVAL;
    *out_raw_high = (v->ch[ch].raw_output != 0u);
    return 0;
}

int bh_pwm_virtual_sample(const bh_pwm_virtual_t *v, uint32_t ch,
                          uint32_t phase_ticks, bool *out_raw_high) {
    if (!vch_valid(v, ch) || !out_raw_high) return -SYS_EINVAL;
    *out_raw_high = (raw_for_phase(v, ch, phase_ticks) != 0u);
    return 0;
}

int bh_pwm_virtual_get_timing(const bh_pwm_virtual_t *v, uint32_t ch,
                              uint32_t *out_period_ticks,
                              uint32_t *out_duty_ticks,
                              bool *out_enabled) {
    if (!vch_valid(v, ch)) return -SYS_EINVAL;
    if (out_period_ticks) *out_period_ticks = v->ch[ch].period_ticks;
    if (out_duty_ticks) *out_duty_ticks = v->ch[ch].duty_ticks;
    if (out_enabled) *out_enabled = (v->ch[ch].enabled != 0u);
    return 0;
}

int bh_pwm_virtual_set_disappeared(bh_pwm_virtual_t *v, bool disappeared) {
    if (!v) return -SYS_EINVAL;
    v->disappeared = disappeared;
    return 0;
}

int bh_pwm_virtual_inject_fault(bh_pwm_virtual_t *v, uint32_t ch,
                                uint32_t fault_mask) {
    if (!vch_valid(v, ch)) return -SYS_EINVAL;
    v->ch[ch].fault_mask |= fault_mask;
    v->channel_fault_mask |= (1u << ch);
    return 0;
}

int bh_pwm_virtual_clear_injected_faults(bh_pwm_virtual_t *v) {
    uint32_t i;
    if (!v) return -SYS_EINVAL;
    v->fail_period_mask = 0u;
    v->fail_period_once_mask = 0u;
    v->fail_duty_mask = 0u;
    v->fail_duty_once_mask = 0u;
    v->fail_enable_mask = 0u;
    v->fail_enable_once_mask = 0u;
    v->fail_disable_mask = 0u;
    v->fail_disable_once_mask = 0u;
    v->fail_polarity_mask = 0u;
    v->channel_fault_mask = 0u;
    for (i = 0u; i < BH_PWM_VIRTUAL_MAX_CHANNELS; i++) {
        v->ch[i].fault_mask = 0u;
    }
    return 0;
}
