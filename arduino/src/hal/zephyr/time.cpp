#include "hal/time.hpp"

#include <zephyr/kernel.h>

namespace HAL {

void Delay(uint32_t ms)
{
    k_msleep(ms);
}

uint32_t Millis()
{
    return k_uptime_get_32();
}

} // namespace HAL
