#include "hal/platform.hpp"
#include <sys/signal.h>
#include <sys/wait.h>
#include <unistd.h>


namespace HAL {

bool went_to_sleep = false;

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
}

void Platform::LightSleep(int timeMs)
{
    usleep(timeMs * 1000);
}

bool Platform::WasResetWakeup()
{
    return went_to_sleep;
}

bool Platform::HasBootLog()
{
    return false;
}

Platform::BootLog Platform::GetBootLog()
{
    return {1, "UNKNOWN"};
}

} //namespace HAL;
