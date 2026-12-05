#include "hal/gpio.hpp"
#include "defs.h"
#include "BuzzerSim.hpp"

#include <cstdio>
#include <unistd.h>
#include <pulse/pulseaudio.h>
#include <pulse/thread-mainloop.h>

namespace HAL {

static BuzzerSim buzzer;
static bool hasLed = false;
static bool hasPower = false;

void GpioModeOutput(int pin)
{
}

void GpioWrite(int pin, bool value)
{
    if (!::isatty(STDOUT_FILENO)) return;     // pipeline: do nothing

    if (pin == BUZZER_PIN) {
        hasLed = !value;
        if (value)
            buzzer.Stop();
        else
            buzzer.Start();
    } else if (pin == MOSFET_PIN) {
        hasPower = !value;
    }

    char buf[64];
    int n = std::snprintf(buf, sizeof buf, "\x1b]2;%s%s\x07", hasPower ? "󱐋" : " ", hasLed ? "⬤" : " ");
    ::write(STDOUT_FILENO, buf, n);
}

} //namespace HAL;
