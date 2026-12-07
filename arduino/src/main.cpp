#ifndef PROMICRO

#include "app/Buzzer.hpp"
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
#else //PROMICRO

#include <Arduino.h>
#include <Adafruit_TinyUSB.h>
#include <bluefruit.h>

bool ok = false;

void setup()
{
    Serial.begin(115200);

    ok = Bluefruit.begin();
    Bluefruit.setName("AOP");

    Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
    Bluefruit.Advertising.addName();
    ok = ok && Bluefruit.Advertising.start(0);  // 0 = no timeout
}

void loop()
{
    delay(2000);
    Serial.println(ok ? "BLE advertising" : "BLE failed");
}
#endif //PROMICRO
