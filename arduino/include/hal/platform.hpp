#pragma once

#include <cstdint>
namespace HAL {

class Platform
{
public:
    static void Setup();

    static void SetPowerNormal();
    static void SetPowerRadio();
    static void DeepSleep();
    static void LightSleep(int timeMs);
    static bool WasResetWakeup();

    struct BootLog
    {
        uint32_t bootCount;
        const char *lastResetReason;
    };

    static bool HasBootLog();
    static BootLog GetBootLog();
};

} //namespace HAL;
