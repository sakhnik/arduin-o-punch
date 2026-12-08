#include "app/Buzzer.hpp"
#include "app/Settings.hpp"
#include "app/OutMux.hpp"
#include "app/Shell.hpp"
#include "app/Bluetooth.hpp"
#include "app/Network.hpp"

#ifndef PROMICRO
#include "app/Operation.hpp"
#include "Printer.hpp"
#endif

#include "hal/serial.hpp"
#include "hal/gpio.hpp"

#ifndef PROMICRO
#include "hal/time.hpp"
#include "hal/platform.hpp"
#endif

Buzzer buzzer;
Settings settings{buzzer};
OutMux outMux;
Shell shell{outMux, settings, buzzer};
Bluetooth bluetooth{outMux, settings, shell};
Network network{outMux, settings, shell, buzzer};

#ifndef PROMICRO
Operation operation{buzzer, settings, outMux, bluetooth, network};
#else
#include <Arduino.h>
#endif //PROMICRO

void setup()
{
    HAL::Serial::Setup();
    HAL::Gpio::Setup();

    buzzer.Setup();
    settings.Setup();

#ifndef PROMICRO
    if (operation.Setup()) {
        while (true) {
            HAL::Delay(1000);
            OUT.Println(F("Failed to initialize"));
        }
    }

    settings.SetupLate();
#endif

    bool initialization_ok = true;

    if (settings.IsKeyDefault()) {
        buzzer.SignalDefaultKey();
        initialization_ok = false;
    }

    shell.Setup();

#ifndef PROMICRO
    shell.SetOperation(&operation);
#endif
    bluetooth.Setup();
    bluetooth.SwitchOn();

#if defined(ENABLE_WIFI) && ENABLE_WIFI
    network.Setup();
#endif

#ifndef PROMICRO
    operation.SetupLate();
#endif //PROMICRO

    if (initialization_ok) {
#ifndef PROMICRO
        if (HAL::Platform::WasResetWakeup()) {
            buzzer.SignalE();
        } else {
#endif //PROMICRO
            buzzer.SignalOk();
#ifndef PROMICRO
        }
#endif //PROMICRO
    }
}

void loop()
{
    // Check the serial for input and prohibit light sleep while the serial is active.
    while (HAL::Serial::Available()) {
        auto ch = HAL::Serial::Read();
        if (0 < ch && ch < 0xf0) {
            shell.PutChar(ch);
#ifndef PROMICRO
            operation.TransitionToActive();
#endif
        }
    }

#ifndef PROMICRO
    operation.Loop();
#else
    delay(100);
#endif //PROMICRO
}

#ifdef NATIVE

#include <unistd.h>

int main(int argc, char *argv[])
{
    setup();
    while (true) {
        loop();
        sleep(0);
    }
    return 0;
}

#endif //NATIVE
