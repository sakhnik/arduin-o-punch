#include "hal/rtc.hpp"
#include "hal/prefs.hpp"

#include <chrono>
#include <cstdint>
#include <mutex>

namespace HAL {

using namespace std::chrono;

static constexpr const char *RTC_PREFS_NAMESPACE = "rtc";
static constexpr const char *RTC_PREFS_OFFSET_KEY = "offset";

// Unix timestamp of 2000-01-01 00:00:00 UTC
static constexpr int64_t RTC_EPOCH_2000 = 946684800;

static std::mutex rtc_mutex;
static int32_t rtc_offset = 0; // RTC seconds since 2000 minus host seconds since 2000

// Host clock in seconds since 2000-01-01 00:00:00 (keeps running while the device is off, like VBAT)
static int64_t HostSeconds()
{
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count() - RTC_EPOCH_2000;
}

static void StoreOffset(int32_t offset)
{
    Prefs prefs(RTC_PREFS_NAMESPACE, false);
    prefs.PutU32(RTC_PREFS_OFFSET_KEY, static_cast<uint32_t>(offset));
}

bool RTC::Setup()
{
    int32_t offset;
    bool stored;

    {
        Prefs prefs(RTC_PREFS_NAMESPACE, false);

        // The key is absent only if both reads return their own default
        uint32_t a = prefs.GetU32(RTC_PREFS_OFFSET_KEY, 0);
        uint32_t b = prefs.GetU32(RTC_PREFS_OFFSET_KEY, UINT32_MAX);
        stored = (a == b);

        if (stored)
            offset = static_cast<int32_t>(a);
        else
            offset = static_cast<int32_t>(-HostSeconds()); // clock reads 2000-01-01 00:00:00 right now

        if (!stored)
            prefs.PutU32(RTC_PREFS_OFFSET_KEY, static_cast<uint32_t>(offset));
    }

    std::lock_guard lock(rtc_mutex);
    rtc_offset = offset;
    return true;
}

AOP::DateTime RTC::Now()
{
    std::lock_guard lock(rtc_mutex);
    return AOP::DateTime::FromUnix(HostSeconds() + rtc_offset + RTC_EPOCH_2000);
}

void RTC::Adjust(const AOP::DateTime &dt)
{
    int32_t offset;

    {
        std::lock_guard lock(rtc_mutex);
        rtc_offset = static_cast<int32_t>((dt.ToUnix() - RTC_EPOCH_2000) - HostSeconds());
        offset = rtc_offset;
    }

    StoreOffset(offset);
}

} // namespace HAL
