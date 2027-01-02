#include "pwm_core.h"
#include "pwm_config.h"
#ifndef BH_PWM_NO_PINCTRL
#include "pinctrl_core.h"
#endif
#include "../../core/device_registry.h"
#include "../../core/driver_registry.h"
#include "bharat/uapi/sys_errno.h"
#include <stddef.h>

/* ------------------------------------------------------------------------- */
/* Legacy driver registration shim (device registry baseline)                 */
/* ------------------------------------------------------------------------- */

static int pwm_probe(device_desc_t *dev) {
    if (!dev || dev->dev_class != CLASS_PWM) return -1;
    return 0;
}

static void pwm_remove(device_desc_t *dev) {
    (void)dev;
}

static driver_desc_t pwm_driver = {
    .name = "pwm-generic",
    .supported_class = CLASS_PWM,
    .match_compatible_id = "generic,pwm",
    .probe = pwm_probe,
    .remove = pwm_remove
};

int pwm_core_init(void) {
    return driver_register(&pwm_driver);
}

int pwm_controller_register(device_desc_t *dev) {
    if (!dev) return -1;
    dev->dev_class = CLASS_PWM;
    return device_register(dev);
}

/* ------------------------------------------------------------------------- */
/* Bounded controller registry and per-channel ownership records              */
/* ------------------------------------------------------------------------- */

typedef enum {
    PWM_CH_FREE = 0,
    PWM_CH_OWNED = 1,
    PWM_CH_FAULTED = 2
} pwm_channel_state_t;

typedef struct {
    uint32_t state;         /* pwm_channel_state_t */
    uint32_t owner;
    uint32_t generation;
    uint32_t period_ticks;
    uint32_t duty_ticks;
    uint32_t clock_divisor;
    uint32_t fault_flags;
    uint8_t polarity;
    uint8_t safe_raw;
    uint8_t enabled;
    uint8_t config_valid;
    uint8_t faulted;
    uint8_t pad;
    bh_pwm_config_t config;
} pwm_channel_record_t;

typedef struct {
    bool active;
    bool has_timer_group;
    bool has_pinmaps;
    bh_pwm_controller_id_t id;
    const char *name;
    void *ctx;
    const bh_pwm_controller_ops_t *ops;
    uint32_t num_channels;
    uint32_t source_clock_hz;
    uint32_t counter_width_bits;
    uint32_t min_period_ticks;
    uint32_t max_period_ticks;
    uint32_t clock_divisor_mask;
    uint32_t capabilities;
    uint32_t group_active[BH_PWM_MAX_CHANNELS_PER_CONTROLLER];
    uint32_t group_period[BH_PWM_MAX_CHANNELS_PER_CONTROLLER];
    uint8_t timer_group[BH_PWM_MAX_CHANNELS_PER_CONTROLLER];
    uint32_t channel_caps[BH_PWM_MAX_CHANNELS_PER_CONTROLLER];
    bh_pwm_pinmap_t pinmaps[BH_PWM_MAX_CHANNELS_PER_CONTROLLER];
    pwm_channel_record_t channels[BH_PWM_MAX_CHANNELS_PER_CONTROLLER];
} pwm_controller_slot_t;

static pwm_controller_slot_t g_controllers[BH_PWM_MAX_CONTROLLERS];
static uint32_t g_next_controller_id = 1u;

/* ------------------------------------------------------------------------- */
/* Arithmetic helpers (32-bit only, no host 64-bit division runtime calls)    */
/* ------------------------------------------------------------------------- */

/* Divide a 64-bit numerator by a 32-bit denominator without using a 64-bit
 * division operator or compiler runtime helper. Fails if the quotient does
 * not fit in 32 bits. Bounded to 64 iterations, no heap, no recursion. */
static bool pwm_div_u64_u32(uint64_t num, uint32_t den, uint32_t *out_q) {
    uint32_t q = 0u;
    uint64_t rem = 0u;
    int bit;
    if (den == 0u || !out_q) return false;
    for (bit = 63; bit >= 0; bit--) {
        rem = (rem << 1) | ((num >> (uint32_t)bit) & 1u);
        if ((q & 0x80000000u) != 0u) return false;
        q <<= 1;
        if (rem >= (uint64_t)den) {
            rem -= (uint64_t)den;
            q |= 1u;
        }
    }
    *out_q = q;
    return true;
}

static bool pwm_divisor_supported(uint32_t mask, uint32_t divisor) {
    uint32_t n;
    if (divisor == 0u) return false;
    for (n = 0u; n < 32u; n++) {
        if ((1u << n) == divisor) return (mask & (1u << n)) != 0u;
    }
    return false;
}

static uint32_t pwm_effective_max_ticks(const pwm_controller_slot_t *s) {
    uint32_t width_max = (s->counter_width_bits >= 32u)
                             ? 0xFFFFFFFFu
                             : ((1u << s->counter_width_bits) - 1u);
    uint32_t max = s->max_period_ticks;
    if (max == 0u || max > width_max) max = width_max;
    return max;
}

typedef struct {
    uint32_t period_ticks;
    uint32_t duty_ticks;
    uint32_t clock_divisor;
} pwm_resolved_t;

/* Divisors are validated powers of two; use a bounded shift instead of a
 * division operator so the core is free of runtime division helpers. */
static uint32_t pwm_divisor_shift(uint32_t divisor) {
    uint32_t shift = 0u;
    uint32_t d = divisor;
    while (d > 1u && shift < 32u) {
        d >>= 1;
        shift++;
    }
    return shift;
}

static int pwm_resolve_for_divisor(const pwm_controller_slot_t *s,
                                   const bh_pwm_config_t *cfg, uint32_t divisor,
                                   pwm_resolved_t *out) {
    uint32_t shift = pwm_divisor_shift(divisor);
    uint32_t tick_clk = (shift >= 32u) ? 0u : (s->source_clock_hz >> shift);
    uint32_t period_ticks = 0u;
    uint32_t duty_ticks = 0u;
    uint32_t min_period = s->min_period_ticks;
    uint32_t max_period = pwm_effective_max_ticks(s);
    uint32_t pmask = cfg->flags & BH_PWM_CFG_PERIOD_MASK;
    uint32_t dmask = cfg->flags & BH_PWM_CFG_DUTY_MASK;
    bool has_period_ns = false;

    if (tick_clk == 0u) return -SYS_EINVAL;
    if (min_period == 0u) min_period = 1u;

    if (pmask == BH_PWM_CFG_PERIOD_TICKS) {
        period_ticks = cfg->period_ticks;
        if (period_ticks == 0u) return -SYS_EINVAL;
    } else if (pmask == BH_PWM_CFG_PERIOD_NS) {
        uint64_t num;
        if (cfg->period_ns == 0u) return -SYS_EINVAL;
        num = (uint64_t)tick_clk * (uint64_t)cfg->period_ns;
        if (!pwm_div_u64_u32(num, 1000000000u, &period_ticks)) return -SYS_EINVAL;
        if (period_ticks == 0u) return -SYS_EINVAL;
        has_period_ns = true;
    } else if (pmask == BH_PWM_CFG_PERIOD_FREQ) {
        /* tick_clk is already source_clock / divisor. */
        if (cfg->frequency_hz == 0u) return -SYS_EINVAL;
        if (!pwm_div_u64_u32((uint64_t)tick_clk, cfg->frequency_hz, &period_ticks)) {
            return -SYS_EINVAL;
        }
        if (period_ticks == 0u) return -SYS_EINVAL;
    } else {
        return -SYS_EINVAL;
    }
    if (period_ticks < min_period || period_ticks > max_period) return -SYS_EINVAL;

    if (dmask == BH_PWM_CFG_DUTY_TICKS) {
        duty_ticks = cfg->duty_ticks;
    } else if (dmask == BH_PWM_CFG_DUTY_NS) {
        uint64_t num;
        if (has_period_ns && cfg->duty_ns > cfg->period_ns) return -SYS_EINVAL;
        if (cfg->duty_ns == 0u) {
            duty_ticks = 0u;
        } else {
            num = (uint64_t)tick_clk * (uint64_t)cfg->duty_ns;
            if (!pwm_div_u64_u32(num, 1000000000u, &duty_ticks)) return -SYS_EINVAL;
            if (duty_ticks == 0u) return -SYS_EINVAL; /* underflow below one tick */
        }
    } else if (dmask == BH_PWM_CFG_DUTY_PERMILLE) {
        uint64_t num;
        if (cfg->duty_permille > 1000u) return -SYS_EINVAL;
        num = (uint64_t)period_ticks * (uint64_t)cfg->duty_permille;
        if (!pwm_div_u64_u32(num, 1000u, &duty_ticks)) return -SYS_EINVAL;
    } else {
        return -SYS_EINVAL;
    }
    if (duty_ticks > period_ticks) return -SYS_EINVAL;

    out->period_ticks = period_ticks;
    out->duty_ticks = duty_ticks;
    out->clock_divisor = divisor;
    return 0;
}

static int pwm_resolve_config(const pwm_controller_slot_t *s,
                              const bh_pwm_config_t *cfg, pwm_resolved_t *out) {
    uint32_t pmask;
    uint32_t dmask;
    int rc = -SYS_EINVAL;
    if (!cfg || !out) return -SYS_EINVAL;
    pmask = cfg->flags & BH_PWM_CFG_PERIOD_MASK;
    dmask = cfg->flags & BH_PWM_CFG_DUTY_MASK;
    if (pmask == 0u || pmask == BH_PWM_CFG_PERIOD_MASK) return -SYS_EINVAL;
    if (dmask == 0u || dmask == BH_PWM_CFG_DUTY_MASK) return -SYS_EINVAL;
    if (cfg->polarity > (uint8_t)BH_PWM_POLARITY_ACTIVE_LOW) return -SYS_EINVAL;

    if (cfg->clock_divisor != 0u) {
        if (!pwm_divisor_supported(s->clock_divisor_mask, cfg->clock_divisor)) {
            return -SYS_ENOSYS;
        }
        return pwm_resolve_for_divisor(s, cfg, cfg->clock_divisor, out);
    }
    {
        uint32_t n;
        for (n = 0u; n < 32u; n++) {
            if ((s->clock_divisor_mask & (1u << n)) == 0u) continue;
            rc = pwm_resolve_for_divisor(s, cfg, (1u << n), out);
            if (rc == 0) return 0;
        }
    }
    return rc;
}

/* ------------------------------------------------------------------------- */
/* Controller and channel lookup                                              */
/* ------------------------------------------------------------------------- */

static void reset_channel_record(pwm_channel_record_t *rec) {
    rec->state = PWM_CH_FREE;
    rec->owner = 0u;
    rec->generation = 0u;
    rec->period_ticks = 0u;
    rec->duty_ticks = 0u;
    rec->clock_divisor = 0u;
    rec->fault_flags = 0u;
    rec->polarity = 0u;
    rec->safe_raw = 0u;
    rec->enabled = 0u;
    rec->config_valid = 0u;
    rec->faulted = 0u;
    rec->pad = 0u;
    rec->config.flags = 0u;
    rec->config.period_ns = 0u;
    rec->config.frequency_hz = 0u;
    rec->config.period_ticks = 0u;
    rec->config.duty_ticks = 0u;
    rec->config.duty_ns = 0u;
    rec->config.duty_permille = 0u;
    rec->config.clock_divisor = 0u;
    rec->config.deadtime_ticks = 0u;
    rec->config.polarity = 0u;
}

static void reset_slot(pwm_controller_slot_t *slot) {
    uint32_t i;
    slot->active = false;
    slot->has_timer_group = false;
    slot->has_pinmaps = false;
    slot->id = 0u;
    slot->name = NULL;
    slot->ctx = NULL;
    slot->ops = NULL;
    slot->num_channels = 0u;
    slot->source_clock_hz = 0u;
    slot->counter_width_bits = 0u;
    slot->min_period_ticks = 0u;
    slot->max_period_ticks = 0u;
    slot->clock_divisor_mask = 0u;
    slot->capabilities = 0u;
    for (i = 0u; i < BH_PWM_MAX_CHANNELS_PER_CONTROLLER; i++) {
        slot->group_active[i] = 0u;
        slot->group_period[i] = 0u;
        slot->timer_group[i] = 0u;
        slot->channel_caps[i] = 0u;
        slot->pinmaps[i].pinctrl_id = 0u;
        slot->pinmaps[i].pin = 0u;
        slot->pinmaps[i].function = 0u;
        slot->pinmaps[i].electrical.pull = BH_GPIO_PULL_NONE;
        slot->pinmaps[i].electrical.drive = BH_GPIO_DRIVE_DEFAULT;
        slot->pinmaps[i].electrical.open_drain = false;
        slot->pinmaps[i].electrical.active_low = false;
        reset_channel_record(&slot->channels[i]);
    }
}

int bh_pwm_core_reset(void) {
    uint32_t i;
    for (i = 0u; i < BH_PWM_MAX_CONTROLLERS; i++) {
        reset_slot(&g_controllers[i]);
    }
    g_next_controller_id = 1u;
    return 0;
}

static int find_slot(bh_pwm_controller_id_t id, uint32_t *out_slot) {
    uint32_t i;
    if (id == 0u || !out_slot) return -SYS_EINVAL;
    for (i = 0u; i < BH_PWM_MAX_CONTROLLERS; i++) {
        if (g_controllers[i].active && g_controllers[i].id == id) {
            *out_slot = i;
            return 0;
        }
    }
    return -SYS_ENODEV;
}

static bool pwm_ops_valid(const bh_pwm_controller_ops_t *ops) {
    if (!ops) return false;
    return ops->set_period != NULL && ops->set_duty != NULL &&
           ops->enable != NULL && ops->disable != NULL;
}

static int validate_handle(const bh_pwm_handle_t *handle, bool allow_faulted,
                           uint32_t *out_slot, uint32_t *out_ch) {
    uint32_t slot = 0u;
    pwm_channel_record_t *rec;
    int rc;
    if (!handle) return -SYS_EINVAL;
    if (handle->controller_id == 0u || handle->owner == 0u) return -SYS_ENOENT;
    rc = find_slot(handle->controller_id, &slot);
    if (rc) return rc;
    if (handle->channel >= g_controllers[slot].num_channels) return -SYS_EINVAL;
    rec = &g_controllers[slot].channels[handle->channel];
    if (rec->state == PWM_CH_FREE) return -SYS_ENOENT;
    if (handle->generation != rec->generation) return -SYS_ENOENT;
    if (handle->owner != rec->owner) return -SYS_EPERM;
    if (rec->state == PWM_CH_FAULTED) return -SYS_EIO;
    if (rec->faulted != 0u && !allow_faulted) return -SYS_EIO;
    if (out_slot) *out_slot = slot;
    if (out_ch) *out_ch = handle->channel;
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Timer-group shared period bookkeeping                                      */
/* ------------------------------------------------------------------------- */

static int check_group_period(const pwm_controller_slot_t *slot, uint32_t ch,
                              uint32_t period_ticks, bool will_enable,
                              bool currently_enabled) {
    uint32_t g;
    uint32_t others;
    if (!slot->has_timer_group || !will_enable) return 0;
    g = slot->timer_group[ch];
    others = slot->group_active[g];
    if (currently_enabled && others > 0u) others--;
    if (others > 0u && slot->group_period[g] != period_ticks) return -SYS_EBUSY;
    return 0;
}

static void update_group(pwm_controller_slot_t *slot, uint32_t ch,
                         bool was_enabled, bool now_enabled, uint32_t period_ticks) {
    uint32_t g;
    if (!slot->has_timer_group) return;
    g = slot->timer_group[ch];
    if (was_enabled && !now_enabled) {
        if (slot->group_active[g] > 0u) slot->group_active[g]--;
        if (slot->group_active[g] == 0u) slot->group_period[g] = 0u;
    } else if (!was_enabled && now_enabled) {
        slot->group_active[g]++;
        slot->group_period[g] = period_ticks;
    } else if (was_enabled && now_enabled) {
        slot->group_period[g] = period_ticks;
    }
}

/* ------------------------------------------------------------------------- */
/* Pinctrl pin ownership integration                                          */
/* ------------------------------------------------------------------------- */

static int pwm_claim_pin(const pwm_controller_slot_t *slot, uint32_t ch,
                         bh_pwm_owner_t owner) {
    const bh_pwm_pinmap_t *m;
    if (!slot->has_pinmaps) return 0;
    m = &slot->pinmaps[ch];
    if (m->pinctrl_id == 0u) return 0; /* internal channel without a pin */
#ifdef BH_PWM_NO_PINCTRL
    (void)owner;
    return -SYS_ENOSYS;
#else
    {
        bh_pinmux_config_t mux;
        mux.function = m->function;
        mux.electrical.pull = m->electrical.pull;
        mux.electrical.drive = m->electrical.drive;
        mux.electrical.open_drain = m->electrical.open_drain;
        mux.electrical.active_low = m->electrical.active_low;
        return bh_pinctrl_pin_configure(m->pinctrl_id, m->pin, owner, &mux);
    }
#endif
}

static int pwm_release_pin(const pwm_controller_slot_t *slot, uint32_t ch,
                           bh_pwm_owner_t owner) {
    const bh_pwm_pinmap_t *m;
    if (!slot->has_pinmaps) return 0;
    m = &slot->pinmaps[ch];
    if (m->pinctrl_id == 0u) return 0;
#ifdef BH_PWM_NO_PINCTRL
    (void)owner;
    return 0;
#else
    return bh_pinctrl_pin_release(m->pinctrl_id, m->pin, owner);
#endif
}

/* ------------------------------------------------------------------------- */
/* Controller lifecycle                                                       */
/* ------------------------------------------------------------------------- */

int bh_pwm_controller_register(const bh_pwm_controller_desc_t *desc,
                               bh_pwm_controller_id_t *out_id) {
    uint32_t i;
    uint32_t width_max;
    uint32_t min_period;
    uint32_t max_period;
    pwm_controller_slot_t *slot = NULL;

    if (!desc || !pwm_ops_valid(desc->ops)) return -SYS_EINVAL;
    if (desc->num_channels == 0u ||
        desc->num_channels > BH_PWM_MAX_CHANNELS_PER_CONTROLLER) {
        return -SYS_EINVAL;
    }
    if (desc->source_clock_hz == 0u) return -SYS_EINVAL;
    if (desc->counter_width_bits == 0u || desc->counter_width_bits > 32u) {
        return -SYS_EINVAL;
    }
    if (desc->clock_divisor_mask == 0u) return -SYS_EINVAL;
    if ((desc->capabilities &
         (BH_PWM_CAP_ACTIVE_HIGH | BH_PWM_CAP_ACTIVE_LOW)) == 0u) {
        return -SYS_EINVAL;
    }
    if ((desc->capabilities & BH_PWM_CAP_ACTIVE_LOW) != 0u &&
        desc->ops->set_polarity == NULL) {
        return -SYS_EINVAL;
    }
    if ((desc->capabilities & BH_PWM_CAP_DEADTIME) != 0u &&
        desc->ops->set_deadtime == NULL) {
        return -SYS_EINVAL;
    }
    width_max = (desc->counter_width_bits >= 32u)
                    ? 0xFFFFFFFFu
                    : ((1u << desc->counter_width_bits) - 1u);
    min_period = (desc->min_period_ticks != 0u) ? desc->min_period_ticks : 1u;
    max_period = (desc->max_period_ticks != 0u) ? desc->max_period_ticks : width_max;
    if (max_period > width_max) return -SYS_EINVAL;
    if (min_period == 0u || min_period > max_period) return -SYS_EINVAL;

    for (i = 0u; i < BH_PWM_MAX_CONTROLLERS; i++) {
        if (!g_controllers[i].active) {
            slot = &g_controllers[i];
            break;
        }
    }
    if (!slot) return -SYS_ENOSPC;

    reset_slot(slot);
    if (g_next_controller_id == 0u) g_next_controller_id = 1u;
    slot->active = true;
    slot->id = g_next_controller_id++;
    slot->name = desc->name;
    slot->ctx = desc->ctx;
    slot->ops = desc->ops;
    slot->num_channels = desc->num_channels;
    slot->source_clock_hz = desc->source_clock_hz;
    slot->counter_width_bits = desc->counter_width_bits;
    slot->min_period_ticks = min_period;
    slot->max_period_ticks = max_period;
    slot->clock_divisor_mask = desc->clock_divisor_mask;
    slot->capabilities = desc->capabilities;
    slot->has_timer_group = (desc->timer_group != NULL);
    slot->has_pinmaps = (desc->pinmaps != NULL);

    for (i = 0u; i < desc->num_channels; i++) {
        if (desc->timer_group) {
            if (desc->timer_group[i] >= desc->num_channels) {
                reset_slot(slot);
                return -SYS_EINVAL;
            }
            slot->timer_group[i] = desc->timer_group[i];
        } else {
            slot->timer_group[i] = (uint8_t)i;
        }
        slot->channel_caps[i] = desc->channel_capabilities
                                    ? desc->channel_capabilities[i]
                                    : desc->capabilities;
        if (desc->pinmaps) {
            const bh_pwm_pinmap_t *m = &desc->pinmaps[i];
            slot->pinmaps[i].pinctrl_id = m->pinctrl_id;
            slot->pinmaps[i].pin = m->pin;
            slot->pinmaps[i].function = m->function;
            slot->pinmaps[i].electrical.pull = m->electrical.pull;
            slot->pinmaps[i].electrical.drive = m->electrical.drive;
            slot->pinmaps[i].electrical.open_drain = m->electrical.open_drain;
            slot->pinmaps[i].electrical.active_low = m->electrical.active_low;
            if (m->pinctrl_id != 0u && m->function == 0u) {
                reset_slot(slot);
                return -SYS_EINVAL;
            }
        }
    }
    if (out_id) *out_id = slot->id;
    return 0;
}

int bh_pwm_controller_unregister(bh_pwm_controller_id_t controller_id) {
    uint32_t s = 0u;
    uint32_t ch;
    int rc;
    int overall = 0;
    pwm_controller_slot_t *slot;
    rc = find_slot(controller_id, &s);
    if (rc) return rc;
    slot = &g_controllers[s];

    /* Safe controller shutdown: every channel is driven to its safe state,
     * pin ownership is released, and every handle is invalidated. */
    for (ch = 0u; ch < slot->num_channels; ch++) {
        pwm_channel_record_t *rec = &slot->channels[ch];
        if (rec->state == PWM_CH_FREE) continue;
        {
            int drc = slot->ops->disable(slot->ctx, ch, rec->safe_raw);
            if (drc != 0) {
                rec->fault_flags |= BH_PWM_FAULT_SAFE_DISABLE;
                overall = -SYS_EIO;
            }
        }
        {
            int prc = pwm_release_pin(slot, ch, rec->owner);
            if (prc != 0) overall = -SYS_EIO;
        }
        if (slot->has_timer_group && rec->enabled) {
            uint32_t g = slot->timer_group[ch];
            if (slot->group_active[g] > 0u) slot->group_active[g]--;
            if (slot->group_active[g] == 0u) slot->group_period[g] = 0u;
        }
        rec->generation++;
        if (rec->generation == 0u) rec->generation = 1u;
        reset_channel_record(rec);
    }
    reset_slot(slot);
    return overall;
}

int bh_pwm_controller_get_info(bh_pwm_controller_id_t controller_id,
                               bh_pwm_controller_info_t *out_info) {
    uint32_t s = 0u;
    uint32_t ch;
    uint32_t owned = 0u;
    int rc = find_slot(controller_id, &s);
    if (rc) return rc;
    if (!out_info) return -SYS_EINVAL;
    for (ch = 0u; ch < g_controllers[s].num_channels; ch++) {
        if (g_controllers[s].channels[ch].state != PWM_CH_FREE) owned++;
    }
    out_info->controller_id = g_controllers[s].id;
    out_info->name = g_controllers[s].name;
    out_info->num_channels = g_controllers[s].num_channels;
    out_info->owned_channels = owned;
    out_info->capabilities = g_controllers[s].capabilities;
    out_info->source_clock_hz = g_controllers[s].source_clock_hz;
    out_info->counter_width_bits = g_controllers[s].counter_width_bits;
    return 0;
}

int bh_pwm_controller_get_capabilities(bh_pwm_controller_id_t controller_id,
                                       bh_pwm_controller_caps_t *out_caps) {
    uint32_t s = 0u;
    int rc = find_slot(controller_id, &s);
    if (rc) return rc;
    if (!out_caps) return -SYS_EINVAL;
    out_caps->controller_id = g_controllers[s].id;
    out_caps->num_channels = g_controllers[s].num_channels;
    out_caps->source_clock_hz = g_controllers[s].source_clock_hz;
    out_caps->counter_width_bits = g_controllers[s].counter_width_bits;
    out_caps->min_period_ticks = g_controllers[s].min_period_ticks;
    out_caps->max_period_ticks = g_controllers[s].max_period_ticks;
    out_caps->clock_divisor_mask = g_controllers[s].clock_divisor_mask;
    out_caps->capabilities = g_controllers[s].capabilities;
    return 0;
}

int bh_pwm_controller_count(uint32_t *out_active, uint32_t *out_capacity) {
    uint32_t i;
    uint32_t active = 0u;
    for (i = 0u; i < BH_PWM_MAX_CONTROLLERS; i++) {
        if (g_controllers[i].active) active++;
    }
    if (out_active) *out_active = active;
    if (out_capacity) *out_capacity = BH_PWM_MAX_CONTROLLERS;
    return 0;
}

int bh_pwm_controller_get_fault(bh_pwm_controller_id_t controller_id,
                                uint32_t *out_fault_mask) {
    uint32_t s = 0u;
    uint32_t ch;
    uint32_t mask = 0u;
    int rc = find_slot(controller_id, &s);
    if (rc) return rc;
    if (!out_fault_mask) return -SYS_EINVAL;
    for (ch = 0u; ch < g_controllers[s].num_channels; ch++) {
        pwm_channel_record_t *rec = &g_controllers[s].channels[ch];
        mask |= rec->fault_flags;
        if ((g_controllers[s].capabilities & BH_PWM_CAP_HW_FAULT) != 0u &&
            g_controllers[s].ops->get_fault != NULL &&
            rec->state != PWM_CH_FREE) {
            uint32_t hw = 0u;
            if (g_controllers[s].ops->get_fault(g_controllers[s].ctx, ch, &hw) == 0) {
                mask |= hw;
            }
        }
    }
    *out_fault_mask = mask;
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Channel discovery and ownership                                            */
/* ------------------------------------------------------------------------- */

int bh_pwm_channel_is_available(bh_pwm_controller_id_t controller_id,
                                uint32_t channel, bool *out_available) {
    uint32_t s = 0u;
    int rc = find_slot(controller_id, &s);
    if (rc) return rc;
    if (channel >= g_controllers[s].num_channels) return -SYS_EINVAL;
    if (!out_available) return -SYS_EINVAL;
    *out_available = (g_controllers[s].channels[channel].state == PWM_CH_FREE);
    return 0;
}

int bh_pwm_channel_get_info(bh_pwm_controller_id_t controller_id, uint32_t channel,
                            bh_pwm_channel_info_t *out_info) {
    uint32_t s = 0u;
    pwm_channel_record_t *rec;
    int rc = find_slot(controller_id, &s);
    if (rc) return rc;
    if (channel >= g_controllers[s].num_channels) return -SYS_EINVAL;
    if (!out_info) return -SYS_EINVAL;
    rec = &g_controllers[s].channels[channel];
    out_info->controller_id = g_controllers[s].id;
    out_info->channel = channel;
    out_info->capabilities = g_controllers[s].channel_caps[channel];
    out_info->available = (rec->state == PWM_CH_FREE);
    out_info->owned = (rec->state != PWM_CH_FREE);
    out_info->enabled = (rec->enabled != 0u);
    out_info->faulted = (rec->faulted != 0u) || (rec->state == PWM_CH_FAULTED);
    return 0;
}

int bh_pwm_channel_acquire(bh_pwm_controller_id_t controller_id, uint32_t channel,
                           bh_pwm_owner_t owner, bh_pwm_handle_t *out_handle) {
    uint32_t s = 0u;
    pwm_channel_record_t *rec;
    int rc;
    if (!out_handle || owner == 0u) return -SYS_EINVAL;
    rc = find_slot(controller_id, &s);
    if (rc) return rc;
    if (channel >= g_controllers[s].num_channels) return -SYS_EINVAL;
    rec = &g_controllers[s].channels[channel];
    if (rec->state == PWM_CH_FAULTED) return -SYS_EIO;
    if (rec->state != PWM_CH_FREE) return -SYS_EBUSY;

    /* Claim the physical pin before touching the PWM block. A conflict with
     * a GPIO user or another alternate-function user fails closed. */
    rc = pwm_claim_pin(&g_controllers[s], channel, owner);
    if (rc != 0) return rc;

    /* Place the backend in a safe inactive state. If the backend fails, roll
     * back the pin ownership claim before returning. */
    rc = g_controllers[s].ops->disable(g_controllers[s].ctx, channel, 0u);
    if (rc != 0) {
        (void)pwm_release_pin(&g_controllers[s], channel, owner);
        return rc < 0 ? rc : -SYS_EIO;
    }

    {
        uint32_t next_gen = rec->generation + 1u;
        if (next_gen == 0u) next_gen = 1u;
        reset_channel_record(rec);
        rec->generation = next_gen;
    }
    rec->state = PWM_CH_OWNED;
    rec->owner = owner;

    out_handle->controller_id = g_controllers[s].id;
    out_handle->channel = channel;
    out_handle->generation = rec->generation;
    out_handle->owner = owner;
    return 0;
}

int bh_pwm_handle_is_valid(const bh_pwm_handle_t *handle, bool *out_valid) {
    int rc;
    if (!out_valid) return -SYS_EINVAL;
    rc = validate_handle(handle, false, NULL, NULL);
    *out_valid = (rc == 0);
    return 0;
}

int bh_pwm_channel_release(bh_pwm_handle_t *handle) {
    uint32_t s = 0u;
    uint32_t ch = 0u;
    pwm_channel_record_t *rec;
    int rc;
    int overall = 0;
    int drc;
    int prc = 0;
    bh_pwm_owner_t owner;
    uint32_t next_gen;
    if (!handle) return -SYS_EINVAL;
    rc = validate_handle(handle, true, &s, &ch);
    if (rc) return rc;
    rec = &g_controllers[s].channels[ch];
    owner = rec->owner;

    /* Explicit safe output state before releasing pin ownership. */
    drc = g_controllers[s].ops->disable(g_controllers[s].ctx, ch, rec->safe_raw);
    if (drc != 0) {
        rec->fault_flags |= BH_PWM_FAULT_SAFE_DISABLE;
        overall = -SYS_EIO;
    }
    prc = pwm_release_pin(&g_controllers[s], ch, owner);
    if (prc != 0) overall = -SYS_EIO;

    if (g_controllers[s].has_timer_group && rec->enabled) {
        uint32_t g = g_controllers[s].timer_group[ch];
        if (g_controllers[s].group_active[g] > 0u) g_controllers[s].group_active[g]--;
        if (g_controllers[s].group_active[g] == 0u) g_controllers[s].group_period[g] = 0u;
    }

    rec->owner = 0u;
    rec->enabled = 0u;
    rec->config_valid = 0u;
    rec->faulted = 0u;
    next_gen = rec->generation + 1u;
    if (next_gen == 0u) next_gen = 1u;
    rec->generation = next_gen;
    rec->state = (overall == 0) ? PWM_CH_FREE : PWM_CH_FAULTED;

    handle->controller_id = 0u;
    handle->channel = 0u;
    handle->generation = 0u;
    handle->owner = 0u;

    if (overall != 0) {
        return (drc != 0) ? (drc < 0 ? drc : -SYS_EIO)
                          : (prc < 0 ? prc : -SYS_EIO);
    }
    reset_channel_record(rec);
    rec->generation = next_gen;
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Deterministic configuration engine                                         */
/* ------------------------------------------------------------------------- */

static int pwm_rollback_channel(pwm_controller_slot_t *slot, uint32_t ch,
                                pwm_channel_record_t *rec, bool use_sync) {
    const bh_pwm_controller_ops_t *ops = slot->ops;
    int rc = 0;
    int r;
    if (rec->config_valid) {
        r = ops->set_period(slot->ctx, ch, rec->period_ticks);
        if (r != 0 && rc == 0) rc = r;
        r = ops->set_duty(slot->ctx, ch, rec->duty_ticks);
        if (r != 0 && rc == 0) rc = r;
        if (ops->set_polarity) {
            r = ops->set_polarity(slot->ctx, ch, rec->polarity);
            if (r != 0 && rc == 0) rc = r;
        }
        if (ops->set_deadtime) {
            r = ops->set_deadtime(slot->ctx, ch, rec->config.deadtime_ticks);
            if (r != 0 && rc == 0) rc = r;
        }
        if (rec->enabled) {
            r = ops->enable(slot->ctx, ch);
            if (r != 0 && rc == 0) rc = r;
        } else {
            r = ops->disable(slot->ctx, ch, rec->safe_raw);
            if (r != 0 && rc == 0) rc = r;
        }
    } else {
        r = ops->disable(slot->ctx, ch, rec->safe_raw);
        if (r != 0 && rc == 0) rc = r;
    }
    if (use_sync && ops->synchronize) {
        r = ops->synchronize(slot->ctx, (1u << ch));
        if (r != 0 && rc == 0) rc = r;
    }
    if (rc != 0) {
        rec->faulted = 1u;
        rec->fault_flags |= BH_PWM_FAULT_ROLLBACK;
        return -SYS_EIO;
    }
    return rc;
}

static void fill_result(bh_pwm_apply_result_t *out, bool requires_stop,
                        bool synchronized, bool rollback_failed,
                        const pwm_resolved_t *res) {
    if (!out) return;
    out->requires_stop = requires_stop;
    out->synchronized = synchronized;
    out->rollback_failed = rollback_failed;
    out->period_ticks = res ? res->period_ticks : 0u;
    out->duty_ticks = res ? res->duty_ticks : 0u;
    out->clock_divisor = res ? res->clock_divisor : 0u;
}

int bh_pwm_channel_configure(const bh_pwm_handle_t *handle,
                             const bh_pwm_config_t *config,
                             bh_pwm_apply_result_t *out_result) {
    uint32_t s = 0u;
    uint32_t ch = 0u;
    pwm_controller_slot_t *slot;
    pwm_channel_record_t *rec;
    pwm_resolved_t res;
    uint32_t caps;
    uint8_t polarity;
    uint8_t safe_raw;
    bool want_enable;
    bool was_configured;
    bool was_enabled;
    bool period_changed;
    bool duty_changed;
    bool requires_stop = false;
    bool use_sync = false;
    bool want_safe_high;
    int rc;
    int f_rc = 0;

    fill_result(out_result, false, false, false, NULL);
    if (!config) return -SYS_EINVAL;
    rc = validate_handle(handle, false, &s, &ch);
    if (rc) return rc;
    slot = &g_controllers[s];
    rec = &slot->channels[ch];

    rc = pwm_resolve_config(slot, config, &res);
    if (rc) return rc;

    caps = slot->channel_caps[ch];
    if (config->polarity == (uint8_t)BH_PWM_POLARITY_ACTIVE_LOW) {
        if ((caps & BH_PWM_CAP_ACTIVE_LOW) == 0u) return -SYS_ENOSYS;
    } else if (config->polarity == (uint8_t)BH_PWM_POLARITY_ACTIVE_HIGH) {
        if ((caps & BH_PWM_CAP_ACTIVE_HIGH) == 0u) return -SYS_ENOSYS;
    } else {
        return -SYS_EINVAL;
    }
    if ((config->flags & BH_PWM_CFG_COMPLEMENTARY) != 0u &&
        (caps & BH_PWM_CAP_COMPLEMENTARY) == 0u) {
        return -SYS_ENOSYS;
    }
    if ((config->flags & BH_PWM_CFG_ONE_SHOT) != 0u &&
        (caps & BH_PWM_CAP_ONE_SHOT) == 0u) {
        return -SYS_ENOSYS;
    }
    if (config->deadtime_ticks > 0u &&
        ((caps & BH_PWM_CAP_DEADTIME) == 0u || slot->ops->set_deadtime == NULL)) {
        return -SYS_ENOSYS;
    }
    if (config->flags & ~(BH_PWM_CFG_PERIOD_MASK | BH_PWM_CFG_DUTY_MASK |
                          BH_PWM_CFG_ENABLE | BH_PWM_CFG_SAFE_HIGH |
                          BH_PWM_CFG_COMPLEMENTARY | BH_PWM_CFG_ONE_SHOT)) {
        return -SYS_EINVAL;
    }

    want_enable = (config->flags & BH_PWM_CFG_ENABLE) != 0u;
    want_safe_high = (config->flags & BH_PWM_CFG_SAFE_HIGH) != 0u;
    polarity = config->polarity;
    safe_raw = (want_safe_high != (polarity == (uint8_t)BH_PWM_POLARITY_ACTIVE_LOW))
                   ? 1u : 0u;

    rc = check_group_period(slot, ch, res.period_ticks, want_enable,
                            rec->enabled != 0u);
    if (rc) return rc;

    was_configured = (rec->config_valid != 0u);
    was_enabled = (rec->enabled != 0u);
    period_changed = !was_configured ||
                     rec->period_ticks != res.period_ticks ||
                     rec->clock_divisor != res.clock_divisor ||
                     rec->polarity != polarity ||
                     rec->config.deadtime_ticks != config->deadtime_ticks;
    duty_changed = !was_configured || rec->duty_ticks != res.duty_ticks;

    if (was_enabled && period_changed) {
        if ((caps & BH_PWM_CAP_SYNC_UPDATE) != 0u && slot->ops->synchronize) {
            use_sync = true;
        } else if ((caps & BH_PWM_CAP_PERIOD_UPDATE) != 0u && !duty_changed) {
            /* Backend explicitly permits period update without stop. */
            use_sync = false;
        } else {
            requires_stop = true;
        }
    }

    /* Pre-activation / stopped path: stop safely first. */
    if (requires_stop) {
        f_rc = slot->ops->disable(slot->ctx, ch, safe_raw);
        if (f_rc != 0) {
            return f_rc < 0 ? f_rc : -SYS_EIO;
        }
    }

    if (f_rc == 0 && period_changed) {
        f_rc = slot->ops->set_period(slot->ctx, ch, res.period_ticks);
    }
    if (f_rc == 0 && duty_changed) {
        f_rc = slot->ops->set_duty(slot->ctx, ch, res.duty_ticks);
    }
    if (f_rc == 0 && slot->ops->set_polarity &&
        (!was_configured || rec->polarity != polarity)) {
        f_rc = slot->ops->set_polarity(slot->ctx, ch, polarity);
    }
    if (f_rc == 0 && slot->ops->set_deadtime &&
        (!was_configured || rec->config.deadtime_ticks != config->deadtime_ticks)) {
        f_rc = slot->ops->set_deadtime(slot->ctx, ch, config->deadtime_ticks);
    }
    if (f_rc == 0) {
        if (want_enable) {
            if (!was_enabled || requires_stop) {
                f_rc = slot->ops->enable(slot->ctx, ch);
            }
        } else {
            if (was_enabled && !requires_stop) {
                f_rc = slot->ops->disable(slot->ctx, ch, safe_raw);
            }
        }
    }
    if (f_rc == 0 && use_sync) {
        f_rc = slot->ops->synchronize(slot->ctx, (1u << ch));
    }

    if (f_rc != 0) {
        int orig = (f_rc < 0) ? f_rc : -SYS_EIO;
        int rb = pwm_rollback_channel(slot, ch, rec, use_sync);
        if (rb != 0) {
            fill_result(out_result, requires_stop, use_sync, true, &res);
            return -SYS_EIO;
        }
        fill_result(out_result, requires_stop, use_sync, false, &res);
        return orig;
    }

    /* Record the applied configuration. */
    rec->config_valid = 1u;
    rec->period_ticks = res.period_ticks;
    rec->duty_ticks = res.duty_ticks;
    rec->clock_divisor = res.clock_divisor;
    rec->polarity = polarity;
    rec->safe_raw = safe_raw;
    rec->enabled = want_enable ? 1u : 0u;
    rec->config.flags = BH_PWM_CFG_PERIOD_TICKS | BH_PWM_CFG_DUTY_TICKS |
                        (want_enable ? BH_PWM_CFG_ENABLE : 0u) |
                        (want_safe_high ? BH_PWM_CFG_SAFE_HIGH : 0u) |
                        (config->flags & (BH_PWM_CFG_COMPLEMENTARY | BH_PWM_CFG_ONE_SHOT));
    rec->config.period_ns = 0u;
    rec->config.frequency_hz = 0u;
    rec->config.period_ticks = res.period_ticks;
    rec->config.duty_ticks = res.duty_ticks;
    rec->config.duty_ns = 0u;
    rec->config.duty_permille = 0u;
    rec->config.clock_divisor = res.clock_divisor;
    rec->config.deadtime_ticks = config->deadtime_ticks;
    rec->config.polarity = polarity;

    update_group(slot, ch, was_enabled, want_enable, res.period_ticks);
    fill_result(out_result, requires_stop, use_sync, false, &res);
    return 0;
}

int bh_pwm_channel_set_duty_ticks(const bh_pwm_handle_t *handle,
                                  uint32_t duty_ticks,
                                  bh_pwm_apply_result_t *out_result) {
    uint32_t s = 0u;
    uint32_t ch = 0u;
    pwm_controller_slot_t *slot;
    pwm_channel_record_t *rec;
    pwm_resolved_t res;
    uint32_t old_duty;
    int rc;
    fill_result(out_result, false, false, false, NULL);
    rc = validate_handle(handle, false, &s, &ch);
    if (rc) return rc;
    slot = &g_controllers[s];
    rec = &slot->channels[ch];
    if (!rec->config_valid) return -SYS_ENOENT;
    if (duty_ticks > rec->period_ticks) return -SYS_EINVAL;

    old_duty = rec->duty_ticks;
    if (duty_ticks != old_duty) {
        rc = slot->ops->set_duty(slot->ctx, ch, duty_ticks);
        if (rc != 0) {
            int orig = rc < 0 ? rc : -SYS_EIO;
            int rb = slot->ops->set_duty(slot->ctx, ch, old_duty);
            if (rb != 0) {
                rec->faulted = 1u;
                rec->fault_flags |= BH_PWM_FAULT_ROLLBACK;
                fill_result(out_result, false, false, true, NULL);
                return -SYS_EIO;
            }
            return orig;
        }
        rec->duty_ticks = duty_ticks;
        rec->config.duty_ticks = duty_ticks;
    }
    res.period_ticks = rec->period_ticks;
    res.duty_ticks = rec->duty_ticks;
    res.clock_divisor = rec->clock_divisor;
    fill_result(out_result, false, false, false, &res);
    return 0;
}

int bh_pwm_channel_enable(const bh_pwm_handle_t *handle) {
    uint32_t s = 0u;
    uint32_t ch = 0u;
    pwm_controller_slot_t *slot;
    pwm_channel_record_t *rec;
    int rc = validate_handle(handle, false, &s, &ch);
    if (rc) return rc;
    slot = &g_controllers[s];
    rec = &slot->channels[ch];
    if (!rec->config_valid) return -SYS_ENOENT;
    if (rec->enabled) return 0;
    rc = check_group_period(slot, ch, rec->period_ticks, true, false);
    if (rc) return rc;
    rc = slot->ops->enable(slot->ctx, ch);
    if (rc != 0) return rc < 0 ? rc : -SYS_EIO;
    rec->enabled = 1u;
    update_group(slot, ch, false, true, rec->period_ticks);
    return 0;
}

int bh_pwm_channel_disable(const bh_pwm_handle_t *handle) {
    uint32_t s = 0u;
    uint32_t ch = 0u;
    pwm_controller_slot_t *slot;
    pwm_channel_record_t *rec;
    int rc = validate_handle(handle, false, &s, &ch);
    if (rc) return rc;
    slot = &g_controllers[s];
    rec = &slot->channels[ch];
    if (!rec->enabled) return 0;
    rc = slot->ops->disable(slot->ctx, ch, rec->safe_raw);
    if (rc != 0) {
        rec->fault_flags |= BH_PWM_FAULT_SAFE_DISABLE;
        return rc < 0 ? rc : -SYS_EIO;
    }
    rec->enabled = 0u;
    update_group(slot, ch, true, false, rec->period_ticks);
    return 0;
}

int bh_pwm_channel_get_config(const bh_pwm_handle_t *handle,
                              bh_pwm_config_t *out_config) {
    uint32_t s = 0u;
    uint32_t ch = 0u;
    pwm_channel_record_t *rec;
    int rc;
    if (!out_config) return -SYS_EINVAL;
    rc = validate_handle(handle, false, &s, &ch);
    if (rc) return rc;
    rec = &g_controllers[s].channels[ch];
    if (!rec->config_valid) return -SYS_ENOENT;
    out_config->flags = rec->config.flags;
    out_config->period_ns = rec->config.period_ns;
    out_config->frequency_hz = rec->config.frequency_hz;
    out_config->period_ticks = rec->period_ticks;
    out_config->duty_ticks = rec->duty_ticks;
    out_config->duty_ns = rec->config.duty_ns;
    out_config->duty_permille = rec->config.duty_permille;
    out_config->clock_divisor = rec->clock_divisor;
    out_config->deadtime_ticks = rec->config.deadtime_ticks;
    out_config->polarity = rec->polarity;
    return 0;
}

int bh_pwm_channel_get_status(const bh_pwm_handle_t *handle, bool *out_enabled,
                              bool *out_faulted) {
    uint32_t s = 0u;
    uint32_t ch = 0u;
    pwm_channel_record_t *rec;
    int rc = validate_handle(handle, true, &s, &ch);
    if (rc) return rc;
    rec = &g_controllers[s].channels[ch];
    if (out_enabled) *out_enabled = (rec->enabled != 0u);
    if (out_faulted) *out_faulted = (rec->faulted != 0u);
    return 0;
}

int bh_pwm_channel_get_fault(const bh_pwm_handle_t *handle, uint32_t *out_fault) {
    uint32_t s = 0u;
    uint32_t ch = 0u;
    pwm_channel_record_t *rec;
    uint32_t mask;
    int rc;
    if (!out_fault) return -SYS_EINVAL;
    rc = validate_handle(handle, true, &s, &ch);
    if (rc) return rc;
    rec = &g_controllers[s].channels[ch];
    mask = rec->fault_flags;
    if ((g_controllers[s].capabilities & BH_PWM_CAP_HW_FAULT) != 0u &&
        g_controllers[s].ops->get_fault != NULL) {
        uint32_t hw = 0u;
        if (g_controllers[s].ops->get_fault(g_controllers[s].ctx, ch, &hw) != 0) {
            return -SYS_EIO;
        }
        mask |= hw;
    }
    *out_fault = mask;
    return 0;
}

int bh_pwm_controller_synchronize(bh_pwm_controller_id_t controller_id,
                                  uint32_t channel_mask) {
    uint32_t s = 0u;
    uint32_t valid_mask;
    int rc = find_slot(controller_id, &s);
    if (rc) return rc;
    if (channel_mask == 0u) return -SYS_EINVAL;
    valid_mask = (g_controllers[s].num_channels >= 32u)
                     ? 0xFFFFFFFFu
                     : ((1u << g_controllers[s].num_channels) - 1u);
    if ((channel_mask & ~valid_mask) != 0u) return -SYS_EINVAL;
    if ((g_controllers[s].capabilities & BH_PWM_CAP_SYNC_UPDATE) == 0u ||
        g_controllers[s].ops->synchronize == NULL) {
        return -SYS_ENOSYS;
    }
    rc = g_controllers[s].ops->synchronize(g_controllers[s].ctx, channel_mask);
    if (rc != 0) return rc < 0 ? rc : -SYS_EIO;
    return 0;
}

int bh_pwm_channel_emergency_stop(const bh_pwm_handle_t *handle) {
    uint32_t s = 0u;
    uint32_t ch = 0u;
    pwm_controller_slot_t *slot;
    pwm_channel_record_t *rec;
    int rc = validate_handle(handle, false, &s, &ch);
    if (rc) return rc;
    slot = &g_controllers[s];
    rec = &slot->channels[ch];
    if ((slot->channel_caps[ch] & BH_PWM_CAP_EMERGENCY_STOP) == 0u ||
        slot->ops->emergency_stop == NULL) {
        return -SYS_ENOSYS;
    }
    rc = slot->ops->emergency_stop(slot->ctx, ch);
    if (rc != 0) return rc < 0 ? rc : -SYS_EIO;
    if (rec->enabled) {
        rec->enabled = 0u;
        update_group(slot, ch, true, false, rec->period_ticks);
    }
    rec->fault_flags |= BH_PWM_FAULT_EMERGENCY_STOP;
    return 0;
}

int bh_pwm_core_get_footprint(uint32_t *out_total, uint32_t *out_per_controller,
                              uint32_t *out_per_channel) {
    if (out_total) *out_total = (uint32_t)sizeof(g_controllers);
    if (out_per_controller) *out_per_controller = (uint32_t)sizeof(pwm_controller_slot_t);
    if (out_per_channel) *out_per_channel = (uint32_t)sizeof(pwm_channel_record_t);
    return 0;
}
