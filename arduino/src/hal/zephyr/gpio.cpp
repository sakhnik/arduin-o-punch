#include "defs.h"
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>

#define LED_NODE DT_ALIAS(led0)

static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(LED_NODE, gpios);

namespace HAL {

void GpioModeOutput(int pin)
{
    if (pin != BUZZER_PIN)
        return;

    while (!gpio_is_ready_dt(&led))
        k_sleep(K_MSEC(10));

    gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE);
}

void GpioWrite(int pin, bool value)
{
    printf("PIN %d -> %d\n", pin, (int)value);
    if (pin == BUZZER_PIN)
        gpio_pin_set_dt(&led, !value);
}

} //namespace HAL;
