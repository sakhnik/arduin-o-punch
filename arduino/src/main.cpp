
#include "app/Buzzer.hpp"
#include "app/Settings.hpp"
#include "app/OutMux.hpp"
#include "app/Shell.hpp"
#include "app/Bluetooth.hpp"

#ifndef __ZEPHYR__
#include "app/Network.hpp"
#include "app/Operation.hpp"
#include "Printer.hpp"
#include "hal/platform.hpp"
#endif
#include "hal/time.hpp"
#include "hal/serial.hpp"

Buzzer buzzer;
Settings settings{buzzer};
OutMux outMux;
Shell shell{outMux, settings, buzzer};
Bluetooth bluetooth{outMux, settings, shell};

#ifndef __ZEPHYR__
Network network{outMux, settings, shell, buzzer};
Operation operation{buzzer, settings, outMux, bluetooth, network};
#endif

void setup()
{
    HAL::Serial::Setup();

    buzzer.Setup();
    settings.Setup();

    bool initialization_ok = true;
#ifndef __ZEPHYR__

    if (operation.Setup()) {
        while (true) {
            HAL::Delay(1000);
            OUT.Println(F("Failed to initialize"));
        }
    }
#endif

    settings.SetupLate();

    if (settings.IsKeyDefault()) {
        buzzer.SignalDefaultKey();
        initialization_ok = false;
    }

    shell.Setup();

#ifndef __ZEPHYR__
    shell.SetOperation(&operation);
#endif

    bluetooth.Setup();

#ifndef __ZEPHYR__

#if defined(ENABLE_WIFI) && ENABLE_WIFI
    network.Setup();
#endif

    operation.SetupLate();
#endif

    if (initialization_ok) {
#ifndef __ZEPHYR__
        if (HAL::Platform::WasResetWakeup()) {
            buzzer.SignalE();
        } else {
#endif
            buzzer.SignalOk();
#ifndef __ZEPHYR__
        }
#endif
    }
}

void loop()
{
    // Check the serial for input and prohibit light sleep while the serial is active.
    while (HAL::Serial::Available()) {
        auto ch = HAL::Serial::Read();
        if (0 < ch && ch < 0xf0) {
            shell.PutChar(ch);
#ifndef __ZEPHYR__
            operation.TransitionToActive();
#endif
        }
    }

#ifndef __ZEPHYR__
    operation.Loop();
#endif
}

#ifndef __ZEPHYR__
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

#else //__ZEPHYR__

int main(void)
{
    auto prev = HAL::Millis();
    setup();
    bool on = false;
    while (true) {
        loop();
        HAL::Task::Yield();
        auto now = HAL::Millis();
        if (now - prev > 10000) {
            prev = now;
            //buzzer.SignalOk();
            if (!on) {
                bluetooth.SwitchOn();
                on = true;
            }
        }
    }
    return 0;
}

#endif //__ZEPHYR__
