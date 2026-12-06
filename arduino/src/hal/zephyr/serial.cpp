#include "hal/serial.hpp"
#include "zephyr/kernel.h"

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>

namespace HAL {

static const struct device *uart = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));

void Serial::Setup()
{
    // Usually initialized by Zephyr already.
    // Check readiness rather than reconfiguring the console UART.
}

size_t Serial::Write(uint8_t byte)
{
    if (!device_is_ready(uart))
        return 0;

    uart_poll_out(uart, byte);
    return 1;
}

size_t Serial::Write(const uint8_t *buffer, size_t size)
{
    for (int i = 0; i < 100 && !device_is_ready(uart); ++i)
        k_sleep(K_MSEC(10));

    if (!device_is_ready(uart))
        return 0;

    for (size_t i = 0; i < size; ++i)
        uart_poll_out(uart, buffer[i]);

    return size;
}

bool Serial::AvailableForWrite()
{
    // Polling UART has no transmit buffer.
    return device_is_ready(uart);
}

static bool hasBufferedByte = false;
static uint8_t bufferedByte;

bool Serial::Available()
{
    if (hasBufferedByte)
        return true;

    if (uart_poll_in(uart, &bufferedByte) == 0) {
        hasBufferedByte = true;
        return true;
    }

    return false;
}

char Serial::Read()
{
    if (!Available())
        return -1;

    hasBufferedByte = false;
    return static_cast<char>(bufferedByte);
}

} // namespace HAL
