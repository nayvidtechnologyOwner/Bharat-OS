#ifndef BHARAT_DRIVER_PWM_CORE_H
#define BHARAT_DRIVER_PWM_CORE_H

#include "../../include/driver_core.h"
#include "gpio_core.h"
#include "pwm_config.h"
#include <stdint.h>
#include <stdbool.h>

/*
 * Bharat-OS portable PWM controller, channel ownership and configuration API.
 *
 * Error status values are negative sys_errno codes (0 = success):
 *   -SYS_EINVAL  invalid argument, arithmetic overflow/underflow, zero period,
 *                duty greater than period, tick count out of range
 *   -SYS_ENODEV  controller does not exist or was removed
 *   -SYS_ENOSPC  controller registry capacity reached
 *   -SYS_EBUSY   channel already acquired, shared timer period conflict, or
 *                pin already owned by an incompatible user
 *   -SYS_EPERM   handle does not belong to the current channel owner
 *   -SYS_ENOENT  stale handle, released channel or unconfigured channel
 *   -SYS_ENOSYS  backend, controller or channel does not support the operation
 *   -SYS_EIO     backend hardware/configuration failure or faulted channel
 *
 * Owner identifiers are opaque numeric tokens. Internal channel ownership
 * rejects conflicting driver use and stale handles. It is NOT a kernel
 * capability. The caller must authorize the capability before it calls this
 * framework.
 */

typedef uint32_t bh_pwm_controller_id_t;
typedef uint32_t bh_pwm_owner_t;

/* Controller and per-channel capability bits. */
#define BH_PWM_CAP_SYNC_UPDATE      (1u << 0) /* synchronized multi-channel update */
#define BH_PWM_CAP_HW_FAULT         (1u << 1) /* hardware fault reporting */
#define BH_PWM_CAP_SAFE_DISABLE     (1u << 2) /* safe disable state supported */
#define BH_PWM_CAP_ACTIVE_HIGH      (1u << 3) /* active-high polarity */
#define BH_PWM_CAP_ACTIVE_LOW       (1u << 4) /* active-low polarity */
#define BH_PWM_CAP_PERIOD_UPDATE    (1u << 5) /* period update while active */
#define BH_PWM_CAP_COMPLEMENTARY    (1u << 6) /* complementary output pair */
#define BH_PWM_CAP_DEADTIME         (1u << 7) /* dead-time insertion */
#define BH_PWM_CAP_ONE_SHOT         (1u << 8) /* one-shot pulse generation */
#define BH_PWM_CAP_EMERGENCY_STOP   (1u << 9) /* hardware emergency-stop input */

/* Fault state bits returned by bh_pwm_channel_get_fault(). */
#define BH_PWM_FAULT_NONE           (0u)
#define BH_PWM_FAULT_HW             (1u << 0) /* backend reported hardware fault */
#define BH_PWM_FAULT_ROLLBACK       (1u << 1) /* rollback after failure failed */
#define BH_PWM_FAULT_EMERGENCY_STOP (1u << 2) /* emergency stop was asserted */
#define BH_PWM_FAULT_SAFE_DISABLE   (1u << 3) /* safe disable failed */

typedef enum {
    BH_PWM_POLARITY_ACTIVE_HIGH = 0,
    BH_PWM_POLARITY_ACTIVE_LOW = 1
} bh_pwm_polarity_t;

/* Configuration source selectors. Exactly one period selector and exactly one
 * duty selector must be set in bh_pwm_config_t.flags. */
#define BH_PWM_CFG_PERIOD_TICKS  (1u << 0)
#define BH_PWM_CFG_PERIOD_NS     (1u << 1)
#define BH_PWM_CFG_PERIOD_FREQ   (1u << 2)
#define BH_PWM_CFG_DUTY_TICKS    (1u << 3)
#define BH_PWM_CFG_DUTY_NS       (1u << 4)
#define BH_PWM_CFG_DUTY_PERMILLE (1u << 5)
#define BH_PWM_CFG_ENABLE        (1u << 6)
#define BH_PWM_CFG_SAFE_HIGH     (1u << 7) /* safe inactive logical level = 1 */
#define BH_PWM_CFG_COMPLEMENTARY (1u << 8)
#define BH_PWM_CFG_ONE_SHOT      (1u << 9)

#define BH_PWM_CFG_PERIOD_MASK \
    (BH_PWM_CFG_PERIOD_TICKS | BH_PWM_CFG_PERIOD_NS | BH_PWM_CFG_PERIOD_FREQ)
#define BH_PWM_CFG_DUTY_MASK \
    (BH_PWM_CFG_DUTY_TICKS | BH_PWM_CFG_DUTY_NS | BH_PWM_CFG_DUTY_PERMILLE)

/* Requested output configuration. Unused fields are ignored based on flags. */
typedef struct {
    uint32_t flags;
    uint32_t period_ns;      /* PERIOD_NS */
    uint32_t frequency_hz;   /* PERIOD_FREQ */
    uint32_t period_ticks;   /* PERIOD_TICKS */
    uint32_t duty_ticks;     /* DUTY_TICKS */
    uint32_t duty_ns;        /* DUTY_NS */
    uint32_t duty_permille;  /* DUTY_PERMILLE, 0..1000 */
    uint32_t clock_divisor;  /* 0 = choose a supported divisor automatically */
    uint32_t deadtime_ticks; /* optional dead time, requires DEADTIME cap */
    uint8_t polarity;        /* bh_pwm_polarity_t */
} bh_pwm_config_t;

/* Result of a configuration or duty transition. */
typedef struct {
    bool requires_stop;    /* channel was stopped to apply safely */
    bool synchronized;     /* synchronized update was requested of the backend */
    bool rollback_failed;  /* rollback failed; channel is marked faulted */
    uint32_t period_ticks; /* resolved period in hardware ticks */
    uint32_t duty_ticks;   /* resolved duty in hardware ticks */
    uint32_t clock_divisor;
} bh_pwm_apply_result_t;

/* Optional board-defined mapping from a PWM channel to a physical output pin.
 * pinctrl_id == 0 means the channel has no physical pin (internal channel). */
typedef struct {
    uint32_t pinctrl_id;
    uint32_t pin;
    uint32_t function; /* alternate function, must not be GPIO function 0 */
    bh_gpio_pin_config_t electrical;
} bh_pwm_pinmap_t;

/* Backend operations. set_period, set_duty, enable and disable are required. */
typedef struct {
    int (*set_period)(void *ctx, uint32_t channel, uint32_t period_ticks);
    int (*set_duty)(void *ctx, uint32_t channel, uint32_t duty_ticks);
    int (*set_polarity)(void *ctx, uint32_t channel, uint8_t polarity);
    int (*enable)(void *ctx, uint32_t channel);
    /* Drive the safe raw output level and stop the output. safe_raw is the
     * electrical level (already translated from the logical safe state). */
    int (*disable)(void *ctx, uint32_t channel, uint32_t safe_raw);
    int (*set_deadtime)(void *ctx, uint32_t channel, uint32_t deadtime_ticks);
    /* Commit pending register writes for the given channel bit mask. */
    int (*synchronize)(void *ctx, uint32_t channel_mask);
    int (*get_fault)(void *ctx, uint32_t channel, uint32_t *out_fault);
    int (*emergency_stop)(void *ctx, uint32_t channel);
} bh_pwm_controller_ops_t;

typedef struct {
    const char *name;
    void *ctx;
    const bh_pwm_controller_ops_t *ops;
    uint32_t num_channels;
    uint32_t source_clock_hz;
    uint32_t counter_width_bits;  /* 1..32 */
    uint32_t min_period_ticks;    /* 0 = 1 */
    uint32_t max_period_ticks;    /* 0 = derived from counter width */
    uint32_t clock_divisor_mask;  /* bit n = divide by 2^n, bit 0 = divide by 1 */
    uint32_t capabilities;        /* BH_PWM_CAP_* */
    /* Optional arrays of num_channels entries. NULL = independent channels and
     * controller capabilities for every channel. timer_group entries must be
     * < num_channels. */
    const uint8_t *timer_group;
    const uint32_t *channel_capabilities;
    const bh_pwm_pinmap_t *pinmaps;
} bh_pwm_controller_desc_t;

typedef struct {
    bh_pwm_controller_id_t controller_id;
    const char *name;
    uint32_t num_channels;
    uint32_t owned_channels;
    uint32_t capabilities;
    uint32_t source_clock_hz;
    uint32_t counter_width_bits;
} bh_pwm_controller_info_t;

typedef struct {
    bh_pwm_controller_id_t controller_id;
    uint32_t num_channels;
    uint32_t source_clock_hz;
    uint32_t counter_width_bits;
    uint32_t min_period_ticks;
    uint32_t max_period_ticks;
    uint32_t clock_divisor_mask;
    uint32_t capabilities;
} bh_pwm_controller_caps_t;

typedef struct {
    bh_pwm_controller_id_t controller_id;
    uint32_t channel;
    uint32_t capabilities;
    bool available;
    bool owned;
    bool enabled;
    bool faulted;
} bh_pwm_channel_info_t;

/* Generation-aware channel handle. */
typedef struct {
    bh_pwm_controller_id_t controller_id;
    uint32_t channel;
    uint32_t generation;
    bh_pwm_owner_t owner;
} bh_pwm_handle_t;

/* Clear all framework state (boot or host-test reset). */
int bh_pwm_core_reset(void);

/* Legacy driver shim API (existing device registry baseline). */
int pwm_core_init(void);
int pwm_controller_register(device_desc_t *dev);

/* Controller lifecycle. */
int bh_pwm_controller_register(const bh_pwm_controller_desc_t *desc,
                               bh_pwm_controller_id_t *out_id);
/* Safely disables every active channel and removes the controller. */
int bh_pwm_controller_unregister(bh_pwm_controller_id_t controller_id);
int bh_pwm_controller_get_info(bh_pwm_controller_id_t controller_id,
                               bh_pwm_controller_info_t *out_info);
int bh_pwm_controller_get_capabilities(bh_pwm_controller_id_t controller_id,
                                       bh_pwm_controller_caps_t *out_caps);
int bh_pwm_controller_count(uint32_t *out_active, uint32_t *out_capacity);
int bh_pwm_controller_get_fault(bh_pwm_controller_id_t controller_id,
                                uint32_t *out_fault_mask);

/* Channel discovery. */
int bh_pwm_channel_is_available(bh_pwm_controller_id_t controller_id,
                                uint32_t channel, bool *out_available);
int bh_pwm_channel_get_info(bh_pwm_controller_id_t controller_id, uint32_t channel,
                            bh_pwm_channel_info_t *out_info);

/* Channel acquisition and release. */
int bh_pwm_channel_acquire(bh_pwm_controller_id_t controller_id, uint32_t channel,
                           bh_pwm_owner_t owner, bh_pwm_handle_t *out_handle);
int bh_pwm_channel_release(bh_pwm_handle_t *handle);
int bh_pwm_handle_is_valid(const bh_pwm_handle_t *handle, bool *out_valid);

/* Configuration, duty update, output control and state retrieval. */
int bh_pwm_channel_configure(const bh_pwm_handle_t *handle,
                             const bh_pwm_config_t *config,
                             bh_pwm_apply_result_t *out_result);
int bh_pwm_channel_set_duty_ticks(const bh_pwm_handle_t *handle,
                                  uint32_t duty_ticks,
                                  bh_pwm_apply_result_t *out_result);
int bh_pwm_channel_enable(const bh_pwm_handle_t *handle);
int bh_pwm_channel_disable(const bh_pwm_handle_t *handle);
int bh_pwm_channel_get_config(const bh_pwm_handle_t *handle,
                              bh_pwm_config_t *out_config);
int bh_pwm_channel_get_status(const bh_pwm_handle_t *handle, bool *out_enabled,
                              bool *out_faulted);
int bh_pwm_channel_get_fault(const bh_pwm_handle_t *handle, uint32_t *out_fault);

/* Synchronized multi-channel update and emergency stop (capability gated). */
int bh_pwm_controller_synchronize(bh_pwm_controller_id_t controller_id,
                                  uint32_t channel_mask);
int bh_pwm_channel_emergency_stop(const bh_pwm_handle_t *handle);

/* Static memory report: total bytes, bytes per controller and bytes per channel. */
int bh_pwm_core_get_footprint(uint32_t *out_total, uint32_t *out_per_controller,
                              uint32_t *out_per_channel);

#endif /* BHARAT_DRIVER_PWM_CORE_H */
