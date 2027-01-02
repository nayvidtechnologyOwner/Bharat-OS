cmake_minimum_required(VERSION 3.20)
project(bharatos_pwm_host_tests C)

set(BH_GPIO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../../core/drivers/bus/gpio)
set(BH_PWM_INCLUDES
    ${BH_GPIO_ROOT}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../core/drivers/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../interface/include
)

# Production sources compiled as freestanding objects with strict warnings.
add_library(bh_pwm_production OBJECT
    ${BH_GPIO_ROOT}/pwm_core.c
    ${BH_GPIO_ROOT}/pwm_virtual.c
    ${BH_GPIO_ROOT}/gpio_core.c
    ${BH_GPIO_ROOT}/gpio_event.c
    ${BH_GPIO_ROOT}/gpio_debounce.c
    ${BH_GPIO_ROOT}/pinctrl_core.c
    ${BH_GPIO_ROOT}/gpio_virtual.c
)
target_include_directories(bh_pwm_production PRIVATE ${BH_PWM_INCLUDES})
target_compile_options(bh_pwm_production PRIVATE
    -std=c11 -ffreestanding -fno-builtin
    -Wall -Wextra -Werror -Werror=implicit-function-declaration
)

add_executable(test_pwm_framework
    test_pwm_framework.c
    host_driver_stubs.c
    $<TARGET_OBJECTS:bh_pwm_production>
)
target_include_directories(test_pwm_framework PRIVATE ${BH_PWM_INCLUDES})
target_compile_options(test_pwm_framework PRIVATE -Wall -Wextra -Werror)

add_executable(pwm_demos
    pwm_demos.c
    host_driver_stubs.c
    $<TARGET_OBJECTS:bh_pwm_production>
)
target_include_directories(pwm_demos PRIVATE ${BH_PWM_INCLUDES})
target_compile_options(pwm_demos PRIVATE -Wall -Wextra -Werror)

# Feature-disabled build: PWM core alone, no pinctrl and no virtual backend.
add_executable(test_pwm_core_only
    test_pwm_core_only.c
    host_driver_stubs.c
    ${BH_GPIO_ROOT}/pwm_core.c
)
target_include_directories(test_pwm_core_only PRIVATE ${BH_PWM_INCLUDES})
target_compile_definitions(test_pwm_core_only PRIVATE BH_PWM_NO_PINCTRL)
target_compile_options(test_pwm_core_only PRIVATE
    -std=c11 -ffreestanding -fno-builtin -Wall -Wextra -Werror
)

enable_testing()
add_test(NAME host_pwm_framework COMMAND test_pwm_framework)
add_test(NAME host_pwm_demos COMMAND pwm_demos)
add_test(NAME host_pwm_core_only COMMAND test_pwm_core_only)
