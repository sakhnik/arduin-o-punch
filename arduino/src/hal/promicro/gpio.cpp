#include "hal/gpio.hpp"
#include "defs.h"
#include <Arduino.h>

namespace HAL {

void Gpio::Setup()
{
    pinMode(LED_BUILTIN, OUTPUT);
    pinMode(MOSFET_PIN, OUTPUT);
}

void Gpio::BuzzerOn(bool value)
{
    digitalWrite(LED_BUILTIN, value ? HIGH : LOW);
}

void Gpio::MosfetOn(bool value)
{
    digitalWrite(MOSFET_PIN, value ? HIGH : LOW);
}

} //namespace HAL;
