#pragma once

#include "../app/OutMux.hpp"
#include "aop/RingBuffer.hpp"
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

class Settings;
class Shell;

namespace Native {

class GattServer;   // BlueZ/D-Bus implementation detail (see Bluetooth.cpp)

class Bluetooth
    : private OutMux::IClient
{
public:
    Bluetooth(OutMux &, Settings &, Shell &, std::string adapterPath = "/org/bluez/hci0");
    ~Bluetooth();

    void Setup();
    void SwitchOn();
    void SwitchOff();
    unsigned GetInactivitySeconds();

private:
    OutMux &_outMux;
    Settings &_settings;
    Shell &_shell;
    std::string _adapterPath;

    std::atomic<bool> _stopRequested{false};
    std::atomic<bool> _running{false};
    AOP::RingBuffer<1024> _outBuffer;
    std::atomic<uint32_t> _lastStdinTimeMs{0};

    std::mutex _txMutex;                // protects _outBuffer and _txPending
    std::condition_variable _txCv;
    bool _txPending = false;
    std::thread _txThread;

    std::unique_ptr<GattServer> _gatt;
    size_t _subscription_handle = -1;

    void _Task();
    bool _Start();
    void _Stop();

    // OutMux::IClient
    void Write(const uint8_t *buffer, size_t size) override;
};

} //namespace Native;
