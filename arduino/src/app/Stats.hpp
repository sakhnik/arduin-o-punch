#pragma once

#include "OperationMode.hpp"
#include "hal/platform.hpp"
#include <cstdint>
#include <cstddef>
#include <string>

class OutMux;

class Stats
    : public HAL::Platform::BootLog
{
public:
    uint8_t version = 0;
    uint32_t timeStats[static_cast<size_t>(OperationMode::Count)];
    // Short platform identifier (esp, nrf, native)
    std::string platform;
    // Typical current (mA) per mode as CSV, as reported by the platform that produced the stats
    std::string currents;
    // Battery voltage in mV, -1 if unknown
    int batteryMv = -1;

    void Print(OutMux &);

private:
    void DumpTimeStats(OutMux &);
};
