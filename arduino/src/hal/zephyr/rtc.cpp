#include "hal/rtc.hpp"

namespace HAL {

bool RTC::Setup()
{
    return true;
}

AOP::DateTime RTC::Now()
{
    return AOP::DateTime{};
}

void RTC::Adjust(const AOP::DateTime &dt)
{
}

} //namespace HAL;
