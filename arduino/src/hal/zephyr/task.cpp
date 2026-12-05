#include "hal/task.hpp"

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

namespace HAL {

struct TaskImpl
{
    struct k_thread thread;
    k_thread_stack_t *stack = nullptr;

    atomic_t stop_requested = ATOMIC_INIT(0);
    atomic_t running = ATOMIC_INIT(0);

    Task::TaskEntry entry = nullptr;
    void *arg = nullptr;
};

static void TaskTrampoline(void *p1, void *, void *)
{
    auto *impl = static_cast<TaskImpl *>(p1);

    impl->entry(impl->arg);

    atomic_set(&impl->running, 0);
}

Task::~Task()
{
    Shutdown();
}

bool Task::Setup(TaskEntry entry, void *arg, const char *name,
                 size_t stack_size, int priority)
{
    if (_handle || !entry)
        return false;

    auto *impl = static_cast<TaskImpl *>(k_calloc(1, sizeof(TaskImpl)));
    if (!impl)
        return false;

    impl->stack = k_thread_stack_alloc(stack_size, 0);
    if (!impl->stack) {
        k_free(impl), impl = nullptr;
        return false;
    }

    impl->entry = entry;
    impl->arg = arg;
    atomic_set(&impl->running, 1);

    // Create suspended, so _handle is published before execution.
    k_thread_create(
        &impl->thread,
        impl->stack,
        stack_size,
        TaskTrampoline,
        impl,
        nullptr,
        nullptr,
        priority,
        0,
        K_FOREVER
    );

    if (name)
        k_thread_name_set(&impl->thread, name);

    _handle = impl;

    k_thread_start(&impl->thread);

    return true;
}

void Task::Shutdown()
{
    auto *impl = static_cast<TaskImpl *>(_handle);
    if (!impl)
        return;

    atomic_set(&impl->stop_requested, 1);

    // Wait until the task terminates.
    k_thread_join(&impl->thread, K_FOREVER);

    k_thread_stack_free(impl->stack);
    k_free(impl), impl = nullptr;

    _handle = nullptr;
}

bool Task::IsRunning() const
{
    auto *impl = static_cast<TaskImpl *>(_handle);
    return impl && atomic_get(&impl->running);
}

void Task::Yield()
{
    k_yield();
}

} // namespace HAL
