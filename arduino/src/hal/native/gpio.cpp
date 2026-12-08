#include "hal/gpio.hpp"
#include "BuzzerSim.hpp"

#include <cstdio>
#include <unistd.h>
#include <pulse/pulseaudio.h>
#include <pulse/thread-mainloop.h>

namespace HAL {

static BuzzerSim buzzer;
static bool hasLed = false;
static bool hasPower = false;

void Gpio::Setup()
{
}

static void DisplayState()
{
    char buf[64];
    int n = std::snprintf(buf, sizeof buf, "\x1b]2;%s%s\x07", hasPower ? "󱐋" : " ", hasLed ? "⬤" : " ");
    ::write(STDOUT_FILENO, buf, n);
}

void Gpio::BuzzerOn(bool value)
{
    if (!::isatty(STDOUT_FILENO)) return;     // pipeline: do nothing
    hasLed = value;
    if (value)
        buzzer.Stop();
    else
        buzzer.Start();
    DisplayState();
}

void Gpio::MosfetOn(bool value)
{
    if (!::isatty(STDOUT_FILENO)) return;     // pipeline: do nothing
    hasPower = value;
    DisplayState();
}

} //namespace HAL;
