#include "hal/serial.hpp"
#include "zephyr/kernel.h"

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/ring_buffer.h>

namespace HAL {

static const struct device *uart = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));

RING_BUF_DECLARE(tx_rb, 512);
RING_BUF_DECLARE(rx_rb, 128);
static K_SEM_DEFINE(tx_space, 0, 1);

static uint8_t pending[64];
static uint32_t pending_len = 0;
static uint32_t pending_pos = 0;

static bool HostConnected()
{
#if DT_NODE_HAS_COMPAT(DT_CHOSEN(zephyr_console), zephyr_cdc_acm_uart)
    uint32_t dtr = 0;
    uart_line_ctrl_get(uart, UART_LINE_CTRL_DTR, &dtr);
    return dtr != 0;
#else
    return true;
#endif
}

// Single pass, no loops: the driver re-invokes us while work remains.
static void uart_isr(const struct device *dev, void *)
{
    uart_irq_update(dev);

    if (uart_irq_rx_ready(dev)) {
        uint8_t buf[32];
        int n;
        while ((n = uart_fifo_read(dev, buf, sizeof(buf))) > 0)
            ring_buf_put(&rx_rb, buf, n); // drops on overflow
    }

    if (uart_irq_tx_ready(dev)) {
        if (pending_pos == pending_len) {
            pending_len = ring_buf_get(&tx_rb, pending, sizeof(pending));
            pending_pos = 0;
            if (pending_len)
                k_sem_give(&tx_space); // room in the ring again
        }

        if (pending_pos == pending_len) {
            uart_irq_tx_disable(dev);
            // Close the race with a concurrent Write() that just queued data.
            if (!ring_buf_is_empty(&tx_rb))
                uart_irq_tx_enable(dev);
        } else {
            int sent = uart_fifo_fill(dev, pending + pending_pos,
                                      pending_len - pending_pos);
            if (sent > 0)
                pending_pos += sent;
        }
    }
}

void Serial::Setup()
{
    if (!device_is_ready(uart))
        return;
    uart_irq_callback_user_data_set(uart, uart_isr, nullptr);
    uart_irq_rx_enable(uart);
}

size_t Serial::Write(uint8_t byte)
{
    return Write(&byte, 1);
}

size_t Serial::Write(const uint8_t *buffer, size_t size)
{
    if (!device_is_ready(uart))
        return 0;

    if (!HostConnected()) {
        // No listener yet: keep what fits so it appears when the host
        // connects, drop the rest, and never block.
        ring_buf_put(&tx_rb, buffer, size);
        uart_irq_tx_enable(uart);
        return size;
    }

    size_t done = 0;
    int stalls = 0;
    while (done < size) {
        size_t n = ring_buf_put(&tx_rb, buffer + done, size - done);
        done += n;
        uart_irq_tx_enable(uart);
        if (done < size) {
            if (k_sem_take(&tx_space, K_MSEC(100)) != 0) {
                if (++stalls >= 5)
                    break;
            } else {
                stalls = 0;
            }
        }
    }
    return done;
}

bool Serial::AvailableForWrite()
{
    return device_is_ready(uart) && ring_buf_space_get(&tx_rb) > 0;
}

bool Serial::Available()
{
    return !ring_buf_is_empty(&rx_rb);
}

char Serial::Read()
{
    uint8_t b;
    if (ring_buf_get(&rx_rb, &b, 1) == 0)
        return -1;
    return static_cast<char>(b);
}

} // namespace HAL
