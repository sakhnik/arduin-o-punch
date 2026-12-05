#pragma once

#ifndef __ZEPHYR__
# include <atomic>
#else
# include <zephyr/sys/atomic.h>
#endif

class ActivityCounter
{
    ActivityCounter() = default;

public:
    static ActivityCounter& Instance();

    void Begin()
    {
#ifdef __ZEPHYR__
        atomic_inc(&counter);
#else
        counter.fetch_add(1);
#endif
    }

    void End()
    {
#ifdef __ZEPHYR__
        atomic_dec(&counter);
#else
        counter.fetch_sub(1);
#endif
    }

    bool IsBusy()
    {
#ifdef __ZEPHYR__
        return atomic_get(&counter) > 0;
#else
        return counter.load() > 0;
#endif
    }

    class Scoped
    {
    public:
        Scoped(ActivityCounter &c = ActivityCounter::Instance())
            : counter(c)
        {
            counter.Begin();
        }

        ~Scoped()
        {
            counter.End();
        }

    private:
        ActivityCounter &counter;
    };

private:
#ifdef __ZEPHYR__
    atomic_t counter = ATOMIC_INIT(0);
#else
    std::atomic<int> counter;
#endif
};
