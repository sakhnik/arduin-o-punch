#include "hal/gpio.hpp"
#include "defs.h"
#include "BuzzerSim.hpp"

#include <cstdio>
#include <unistd.h>
#include <pulse/pulseaudio.h>
#include <pulse/thread-mainloop.h>

namespace HAL {

static BuzzerSim buzzer;

void GpioModeOutput(int pin)
{
    //printf("GPIO %d: OUTPUT\n", pin);
}

void GpioWrite(int pin, bool value)
{
    if (!::isatty(STDOUT_FILENO)) return;     // pipeline: do nothing
    char buf[64];
    int n = std::snprintf(buf, sizeof buf, "\x1b]2;GPIO %d: %s\x07", pin, value ? "HIGH" : "LOW");
    ::write(STDOUT_FILENO, buf, n);

    if (pin == BUZZER_PIN) {
        if (value)
            buzzer.Stop();
        else
            buzzer.Start();
    }
    //printf("GPIO %d: %s\n", pin, value ? "HIGH" : "LOW");
}

} //namespace HAL;
