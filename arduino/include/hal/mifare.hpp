#pragma once

#include "aop/ErrorCode.hpp"
#include "aop/IMifare.hpp"

namespace HAL {

class Mifare
{
public:
    static void Setup();
    static bool SelfCheck();

    static AOP::IMifare* Get();
    static void Reset();
    static AOP::ErrorCode DetectCard();
    static void StopCard();
};

} //namespace HAL;
