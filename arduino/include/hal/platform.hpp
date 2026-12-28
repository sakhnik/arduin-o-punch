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

    // Short platform identifier: esp, nrf, native
    static const char *GetName();

    // Typical current draw (mA) per OperationMode (Active, Eco, BLE, WiFi, Sleep) as CSV.
    static const char *GetModeCurrents();

    // Battery voltage in millivolts, or -1 if the platform can't measure it
    static int GetBatteryMillivolts();

    static bool HasBootLog();
    static BootLog GetBootLog();
};

} //namespace HAL;
