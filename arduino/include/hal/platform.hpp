#pragma once

#include <cstdint>
#include <string>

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
        std::string lastResetReason;
    };

    static bool HasBootLog();
    static BootLog GetBootLog();
};

} //namespace HAL;
