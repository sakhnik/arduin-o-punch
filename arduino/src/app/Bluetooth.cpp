#include "Bluetooth.hpp"
#if defined(ESP32)
# include "../esp32/Bluetooth.hpp"
#elif defined(NATIVE)
# include "../native/Bluetooth.hpp"
#elif defined(__ZEPHYR__)
# include "../zephyr/Bluetooth.hpp"
#else
# include <climits>
#endif

namespace {

#if defined(ESP32)
using ImplT = Esp32::Bluetooth;
#elif defined(NATIVE)
using ImplT = Native::Bluetooth;
#elif defined(__ZEPHYR__)
using ImplT = Nrf::Bluetooth;
#else

struct Impl
{
    Impl(OutMux &, Settings &, Shell &) { }

    void Setup() { }
    void SwitchOn() { }
    void SwitchOff() { }
    unsigned GetInactivitySeconds() { return UINT_MAX; }
};
using ImplT = Impl;

#endif

} //namespace;

Bluetooth::Bluetooth(OutMux &outMux, Settings &settings, Shell &shell)
    : _impl{new ImplT(outMux, settings, shell)}
{
}

Bluetooth::~Bluetooth()
{
    delete static_cast<ImplT *>(_impl);
}

void Bluetooth::Setup()
{
    static_cast<ImplT *>(_impl)->Setup();
}

void Bluetooth::SwitchOn()
{
    static_cast<ImplT *>(_impl)->SwitchOn();
}

void Bluetooth::SwitchOff()
{
    static_cast<ImplT *>(_impl)->SwitchOff();
}

unsigned Bluetooth::GetInactivitySeconds()
{
    return static_cast<ImplT *>(_impl)->GetInactivitySeconds();
}
