#include "hal/queue.hpp"

#include <zephyr/kernel.h>

namespace HAL {

struct QueueImpl
{
    struct k_msgq queue;
};

Queue::~Queue()
{
    Shutdown();
}

bool Queue::Setup(size_t capacity, size_t item_size)
{
    if (_handle || capacity == 0 || item_size == 0)
        return false;

    auto *impl = static_cast<QueueImpl *>(k_malloc(sizeof(QueueImpl)));
    if (!impl)
        return false;

    //new (impl) QueueImpl;

    int result = k_msgq_alloc_init(&impl->queue, item_size, capacity);
    if (result != 0) {
        delete impl;
        return false;
    }

    _handle = impl;
    return true;
}

void Queue::Shutdown()
{
    auto *impl = static_cast<QueueImpl *>(_handle);
    if (!impl)
        return;

    k_msgq_cleanup(&impl->queue);

    //impl->~QueueImpl();
    k_free(impl);

    _handle = nullptr;
}

bool Queue::Send(const void *item, uint32_t timeout_ms)
{
    auto *impl = static_cast<QueueImpl *>(_handle);
    if (!impl || !item)
        return false;

    k_timeout_t timeout = timeout_ms == WaitForever
        ? K_FOREVER
        : K_MSEC(timeout_ms);

    return k_msgq_put(&impl->queue, item, timeout) == 0;
}

bool Queue::Receive(void *item, uint32_t timeout_ms)
{
    auto *impl = static_cast<QueueImpl *>(_handle);
    if (!impl || !item)
        return false;

    k_timeout_t timeout = timeout_ms == WaitForever
        ? K_FOREVER
        : K_MSEC(timeout_ms);

    return k_msgq_get(&impl->queue, item, timeout) == 0;
}

size_t Queue::Size() const
{
    auto *impl = static_cast<QueueImpl *>(_handle);
    if (!impl)
        return 0;

    return k_msgq_num_used_get(&impl->queue);
}

} // namespace HAL
