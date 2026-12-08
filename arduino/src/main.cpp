#include "app/Buzzer.hpp"
#include "app/Settings.hpp"
#include "app/OutMux.hpp"
#include "app/Shell.hpp"
#include "app/Bluetooth.hpp"
#include "app/Network.hpp"
#include "app/Operation.hpp"
#include "Printer.hpp"
#include "hal/serial.hpp"
#include "hal/gpio.hpp"
#include "hal/time.hpp"
#include "hal/platform.hpp"
#ifdef PROMICRO
# include <Arduino.h>
#endif

Buzzer buzzer;
Settings settings{buzzer};
OutMux outMux;
Shell shell{outMux, settings, buzzer};
Bluetooth bluetooth{outMux, settings, shell};
Network network{outMux, settings, shell, buzzer};
Operation operation{buzzer, settings, outMux, bluetooth, network};

void setup()
{
    HAL::Serial::Setup();
    HAL::Gpio::Setup();

    buzzer.Setup();
    settings.Setup();

    if (operation.Setup()) {
        while (true) {
            HAL::Delay(1000);
            OUT.Println(F("Failed to initialize"));
        }
    }

    settings.SetupLate();

    bool initialization_ok = true;

    if (settings.IsKeyDefault()) {
        buzzer.SignalDefaultKey();
        initialization_ok = false;
    }

    shell.Setup();
    shell.SetOperation(&operation);

    bluetooth.Setup();
#ifdef PROMICRO
    bluetooth.SwitchOn();
#endif

#if defined(ENABLE_WIFI) && ENABLE_WIFI
    network.Setup();
#endif

    operation.SetupLate();

    if (initialization_ok) {
        if (HAL::Platform::WasResetWakeup()) {
            buzzer.SignalE();
        } else {
            buzzer.SignalOk();
        }
    }
}

void loop()
{
    // Check the serial for input and prohibit light sleep while the serial is active.
    while (HAL::Serial::Available()) {
        auto ch = HAL::Serial::Read();
        if (0 < ch && ch < 0xf0) {
            shell.PutChar(ch);
            operation.TransitionToActive();
        }
    }

    operation.Loop();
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
