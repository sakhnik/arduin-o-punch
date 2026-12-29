#include "hal/gpio.hpp"
#include "pins.h"
#include <Arduino.h>

namespace HAL {

static constexpr bool BUZZER_IS_ACTIVE = true;

// Passive buzzer: driven with a square wave near its resonant frequency.
static constexpr unsigned BUZZER_FREQ_HZ = 2700;

void Gpio::Setup()
{
    pinMode(LED_PIN, OUTPUT);
    pinMode(BUZZER_PIN, OUTPUT);
    pinMode(MOSFET_PIN, OUTPUT);
}

void Gpio::BuzzerOn(bool value)
{
    digitalWrite(LED_PIN, value ? HIGH : LOW);
    if (BUZZER_IS_ACTIVE) {
        digitalWrite(BUZZER_PIN, value ? HIGH : LOW);
    } else {
        if (value) {
            tone(BUZZER_PIN, BUZZER_FREQ_HZ);
        } else {
            noTone(BUZZER_PIN);
            digitalWrite(BUZZER_PIN, LOW); // keep the passive buzzer unpowered
        }
    }
}

void Gpio::MosfetOn(bool value)
{
    digitalWrite(MOSFET_PIN, value ? HIGH : LOW);
}

} //namespace HAL;
