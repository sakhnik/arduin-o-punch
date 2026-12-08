#pragma once

#include "../app/OutMux.hpp"
#include "aop/RingBuffer.hpp"
#include "hal/mutex.hpp"
#include <Arduino.h>   // brings in FreeRTOS on the Adafruit nRF52 core
#include <semphr.h>
#include <atomic>

class Settings;
class Shell;

namespace Nrf52 {

class Bluetooth
    : private OutMux::IClient
{
public:
    Bluetooth(OutMux &, Settings &, Shell &);
    virtual ~Bluetooth() = default;

    void Setup();
    void SwitchOn();
    void SwitchOff();
    unsigned GetInactivitySeconds();

private:
    OutMux &_outMux;
    Settings &_settings;
    Shell &_shell;
    std::atomic<bool> _stopRequested{false};
    AOP::RingBuffer<1024> _outBuffer;
    std::atomic<unsigned long> _lastStdinTimeMs{0};
    HAL::Mutex _txMutex;
    SemaphoreHandle_t _txSignal = nullptr;
    volatile TaskHandle_t _taskHandle = nullptr;
    bool _initialized = false;

    static void _TaskEntry(void *arg);
    void _Task();
    void _InitOnce();
    void _Start();
    void _Stop();

    // OutMux::IClient
    void Write(const uint8_t *buffer, size_t size) override;
};

} //namespace Nrf52;
