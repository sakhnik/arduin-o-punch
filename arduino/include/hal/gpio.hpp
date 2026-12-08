#pragma once

namespace HAL {

struct Gpio
{
    static void Setup();
    static void BuzzerOn(bool value);
    static void MosfetOn(bool value);
};

} //namespace HAL;
