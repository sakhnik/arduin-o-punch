#include "hal/platform.hpp"
#include <sys/signal.h>
#include <sys/wait.h>
#include <unistd.h>


namespace HAL {

bool went_to_sleep = false;
uint32_t bootCount = 1;
const char *lastResetReason = "START";

void Platform::Setup()
{
}

void Platform::SetPowerNormal()
{
}

void Platform::SetPowerRadio()
{
}

void Platform::DeepSleep()
{
    went_to_sleep = true;
    raise(SIGSTOP);
    ++bootCount;
    lastResetReason = "DEEP_SLEEP";
}

void Platform::LightSleep(int timeMs)
{
    usleep(timeMs * 1000);
}

bool Platform::WasResetWakeup()
{
    return went_to_sleep;
}

const char *Platform::GetName()
{
    return "native";
}

const char *Platform::GetModeCurrents()
{
    // Order: Active, Eco, BLE, WiFi, Sleep
    return "20,10,100,100,0.05";
}

int Platform::GetBatteryMillivolts()
{
    return -1;
}

bool Platform::HasBootLog()
{
    return false;
}

Platform::BootLog Platform::GetBootLog()
{
    return {bootCount, lastResetReason};
}

} //namespace HAL;
