
#include "app/Buzzer.hpp"

#ifndef __ZEPHYR__
#include "app/Settings.hpp"
#include "app/Shell.hpp"
#include "app/Bluetooth.hpp"
#include "app/Network.hpp"
#include "app/OutMux.hpp"
#include "app/Operation.hpp"
#include "Printer.hpp"
#include "hal/serial.hpp"
#include "hal/time.hpp"
#include "hal/platform.hpp"
#endif

Buzzer buzzer;
#ifndef __ZEPHYR__
Settings settings{buzzer};
OutMux outMux;
Shell shell{outMux, settings, buzzer};

Bluetooth bluetooth{outMux, settings, shell};
Network network{outMux, settings, shell, buzzer};
Operation operation{buzzer, settings, outMux, bluetooth, network};
#endif

void setup()
{
#ifndef __ZEPHYR__
    HAL::Serial::Setup();
#endif

    buzzer.Setup();

    bool initialization_ok = true;
#ifndef __ZEPHYR__
    settings.Setup();

    if (operation.Setup()) {
        while (true) {
            HAL::Delay(1000);
            OUT.Println(F("Failed to initialize"));
        }
    }

    settings.SetupLate();

    if (settings.IsKeyDefault()) {
        buzzer.SignalDefaultKey();
        initialization_ok = false;
    }

    shell.Setup();

    shell.SetOperation(&operation);
    bluetooth.Setup();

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

#ifndef __ZEPHYR__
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

#else //__ZEPHYR__

#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>

int main(void)
{
    setup();
    while (true) {
        //loop();
        //sleep(0);
        printf("Hello\n");
        k_msleep(1000);
    }
    return 0;
}

#endif //__ZEPHYR__
