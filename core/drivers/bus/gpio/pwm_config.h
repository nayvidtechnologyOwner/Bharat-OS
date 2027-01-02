#ifndef BHARAT_DRIVER_PWM_CONFIG_H
#define BHARAT_DRIVER_PWM_CONFIG_H

/*
 * Compile-time bounds for the Bharat-OS PWM framework.
 *
 * Every macro can be overridden by the board/product build. All state is
 * statically allocated from these limits. There is no heap allocation.
 *
 * Synchronization contract:
 *   - Registration, acquisition, release and configuration are control-plane
 *     operations. Call them from thread context (single writer) or protect the
 *     call with the board's PWM framework lock.
 *   - There is no interrupt-facing entry point in this core. Backends that
 *     report hardware faults are polled with bh_pwm_channel_get_fault().
 */

#ifndef BH_PWM_MAX_CONTROLLERS
#define BH_PWM_MAX_CONTROLLERS 4u
#endif

#ifndef BH_PWM_MAX_CHANNELS_PER_CONTROLLER
#define BH_PWM_MAX_CHANNELS_PER_CONTROLLER 8u
#endif

#if (BH_PWM_MAX_CHANNELS_PER_CONTROLLER > 16u)
#define BH_PWM_VIRTUAL_MAX_CHANNELS 16u
#else
#define BH_PWM_VIRTUAL_MAX_CHANNELS BH_PWM_MAX_CHANNELS_PER_CONTROLLER
#endif

#endif /* BHARAT_DRIVER_PWM_CONFIG_H */
