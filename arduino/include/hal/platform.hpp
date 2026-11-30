#pragma once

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
};

} //namespace HAL;
