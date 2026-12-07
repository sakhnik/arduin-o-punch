#pragma once

#include "../app/OutMux.hpp"
#include "aop/RingBuffer.hpp"
#include <zephyr/kernel.h>
#include <atomic>

class Settings;
class Shell;

namespace Nrf {

// Single instance only: Zephyr callbacks carry no user context.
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

    // Reboot into the Adafruit bootloader's BLE DFU mode
    [[noreturn]] void EnterOtaDfu();

    // Called from the GATT write callback
    void OnStdin(const uint8_t *data, size_t size);

private:
    OutMux &_outMux;
    Settings &_settings;
    Shell &_shell;
    std::atomic<bool> _running{false};
    std::atomic<bool> _stopRequested{false};
    std::atomic<uint32_t> _lastStdinTimeMs{0};
    AOP::RingBuffer<1024> _outBuffer;
    k_mutex _txMutex;
    k_sem _txSignal;
    k_thread _thread;

    static void _TaskEntry(void *self, void *, void *);
    void _Task();
    bool _Start();
    void _Stop();

    // OutMux::IClient
    void Write(const uint8_t *buffer, size_t size) override;
};

} //namespace Nrf
