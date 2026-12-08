#include "hal/gpio.hpp"
#include "pins.h"
#include <Arduino.h>

namespace HAL {

void Gpio::Setup()
{
    pinMode(LED_PIN, OUTPUT);
    pinMode(BUZZER_PIN, OUTPUT);
    pinMode(MOSFET_PIN, OUTPUT);
}

void Gpio::BuzzerOn(bool value)
{
    digitalWrite(LED_PIN, value ? HIGH : LOW);
    digitalWrite(BUZZER_PIN, value ? HIGH : LOW);
}

void Gpio::MosfetOn(bool value)
{
    digitalWrite(MOSFET_PIN, value ? HIGH : LOW);
}

} //namespace HAL;
