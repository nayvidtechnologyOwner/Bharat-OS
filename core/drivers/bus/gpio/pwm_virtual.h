#ifndef BHARAT_DRIVER_PWM_VIRTUAL_H
#define BHARAT_DRIVER_PWM_VIRTUAL_H

#include "pwm_core.h"

/*
 * Reusable virtual PWM controller backend.
 *
 * The caller owns the bh_pwm_virtual_t instance (static storage, no heap).
 * The backend exercises the real PWM controller interfaces and exposes the
 * virtual output state and timing for deterministic host validation.
 * Simulated time advances only through bh_pwm_virtual_advance(); there are no
 * sleeps and no wall-clock reads.
 */

typedef struct {
    uint32_t num_channels;
    uint32_t source_clock_hz;
    uint32_t counter_width_bits;
    uint32_t min_period_ticks;   /* 0 = 1 */
    uint32_t max_period_ticks;   /* 0 = derived from counter width */
    uint32_t clock_divisor_mask;
    uint32_t capabilities;       /* 0 = default full feature mask */
    const uint8_t *timer_group;  /* optional, num_channels entries */
    const uint32_t *channel_capabilities; /* optional */
    const bh_pwm_pinmap_t *pinmaps;       /* optional */
} bh_pwm_virtual_config_t;

typedef struct {
    uint32_t period_ticks;
    uint32_t duty_ticks;
    uint32_t deadtime_ticks;
    uint32_t fault_mask;
    uint32_t raw_output;
    uint32_t period_calls;
    uint32_t duty_calls;
    uint32_t enable_calls;
    uint32_t disable_calls;
    uint32_t polarity_calls;
    uint32_t deadtime_calls;
    uint8_t polarity;
    uint8_t safe_raw;
    uint8_t enabled;
    uint8_t pad;
} bh_pwm_virtual_channel_t;

typedef struct bh_pwm_virtual {
    bh_pwm_virtual_config_t cfg;
    bh_pwm_controller_id_t controller_id;
    bool registered;
    bool disappeared;
    bool has_timer_group;
    bool has_pinmaps;
    uint8_t timer_group[BH_PWM_VIRTUAL_MAX_CHANNELS];
    uint32_t channel_caps[BH_PWM_VIRTUAL_MAX_CHANNELS];
    bh_pwm_pinmap_t pinmaps[BH_PWM_VIRTUAL_MAX_CHANNELS];
    bh_pwm_virtual_channel_t ch[BH_PWM_VIRTUAL_MAX_CHANNELS];
    uint32_t now_ticks;
    uint32_t backend_calls;
    uint32_t period_calls;
    uint32_t duty_calls;
    uint32_t enable_calls;
    uint32_t disable_calls;
    uint32_t sync_calls;
    uint32_t polarity_calls;
    uint32_t deadtime_calls;
    uint32_t emergency_calls;
    /* Failure injection. *_once masks clear after one failure. */
    uint32_t fail_period_mask;
    uint32_t fail_period_once_mask;
    uint32_t fail_duty_mask;
    uint32_t fail_duty_once_mask;
    uint32_t fail_enable_mask;
    uint32_t fail_enable_once_mask;
    uint32_t fail_disable_mask;
    uint32_t fail_disable_once_mask;
    uint32_t fail_polarity_mask;
    uint32_t channel_fault_mask;
} bh_pwm_virtual_t;

int bh_pwm_virtual_init(bh_pwm_virtual_t *v, const bh_pwm_virtual_config_t *cfg);
int bh_pwm_virtual_register(bh_pwm_virtual_t *v,
                            bh_pwm_controller_id_t *out_controller_id);
int bh_pwm_virtual_unregister(bh_pwm_virtual_t *v);

/* Advance simulated time by delta ticks and refresh raw outputs. */
int bh_pwm_virtual_advance(bh_pwm_virtual_t *v, uint32_t delta_ticks);
/* Read the raw electrical output driven at the current simulated time. */
int bh_pwm_virtual_get_output(const bh_pwm_virtual_t *v, uint32_t channel,
                              bool *out_raw_high);
/* Evaluate the waveform at an explicit phase inside the period. */
int bh_pwm_virtual_sample(const bh_pwm_virtual_t *v, uint32_t channel,
                          uint32_t phase_ticks, bool *out_raw_high);
/* Read the simulated timing registers of one channel. */
int bh_pwm_virtual_get_timing(const bh_pwm_virtual_t *v, uint32_t channel,
                              uint32_t *out_period_ticks,
                              uint32_t *out_duty_ticks,
                              bool *out_enabled);

int bh_pwm_virtual_set_disappeared(bh_pwm_virtual_t *v, bool disappeared);
/* Inject a hardware fault flag on a channel (reported through get_fault). */
int bh_pwm_virtual_inject_fault(bh_pwm_virtual_t *v, uint32_t channel,
                                uint32_t fault_mask);
int bh_pwm_virtual_clear_injected_faults(bh_pwm_virtual_t *v);

#endif /* BHARAT_DRIVER_PWM_VIRTUAL_H */
