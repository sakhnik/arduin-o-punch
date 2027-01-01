#include "Bluetooth.hpp"
#if defined(ESP32)
# include "../esp32/Bluetooth.hpp"
#elif defined(PROMICRO)
# include "../promicro/Bluetooth.hpp"
#elif defined(NATIVE)
# include "../native/Bluetooth.hpp"
#else
# include <climits>
#endif

namespace {

#if defined(ESP32)
using ImplT = Esp32::Bluetooth;
#elif defined(PROMICRO)
using ImplT = Nrf52::Bluetooth;
#elif defined(NATIVE)
using ImplT = Native::Bluetooth;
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
