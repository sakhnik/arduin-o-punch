#include "hal/mutex.hpp"

#include <zephyr/kernel.h>
#include <zephyr/sys/__assert.h>

namespace HAL {

struct Impl
{
    struct k_mutex mutex;
};

Mutex::Mutex()
    : _impl{new Impl()}
{
    auto *impl = static_cast<Impl *>(_impl);
    int rc = k_mutex_init(&impl->mutex);
    __ASSERT(rc == 0, "k_mutex_init failed: %d", rc);
    ARG_UNUSED(rc);
}

Mutex::~Mutex()
{
    // Zephyr has no k_mutex_destroy(); nothing to release but the wrapper.
    auto *impl = static_cast<Impl *>(_impl);
    delete impl;
}

void Mutex::lock()
{
    auto *impl = static_cast<Impl *>(_impl);
    int rc = k_mutex_lock(&impl->mutex, K_FOREVER);
    __ASSERT(rc == 0, "k_mutex_lock failed: %d", rc);
    ARG_UNUSED(rc);
}

void Mutex::unlock()
{
    auto *impl = static_cast<Impl *>(_impl);
    int rc = k_mutex_unlock(&impl->mutex);
    __ASSERT(rc == 0, "k_mutex_unlock failed: %d", rc);
    ARG_UNUSED(rc);
}

} // namespace HAL
