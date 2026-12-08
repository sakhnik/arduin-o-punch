#include "hal/gpio.hpp"
#include "defs.h"
#include <Arduino.h>

namespace HAL {

void Gpio::Setup()
{
    pinMode(BUZZER_PIN, OUTPUT);
    pinMode(MOSFET_PIN, OUTPUT);
}

void Gpio::BuzzerOn(bool value)
{
    digitalWrite(BUZZER_PIN, value ? LOW : HIGH);
}

void Gpio::MosfetOn(bool value)
{
    digitalWrite(MOSFET_PIN, value ? LOW : HIGH);
}

} //namespace HAL;
