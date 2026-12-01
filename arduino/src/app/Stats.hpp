#pragma once

#include "OperationMode.hpp"
#include "hal/platform.hpp"
#include <cstdint>
#include <cstddef>

class OutMux;

#pragma pack(push, 1)

class Stats
    : public HAL::Platform::BootLog
{
public:
    uint16_t size = sizeof(Stats);
    uint8_t version = 0;
    uint32_t timeStats[static_cast<size_t>(OperationMode::Count)];

    void ToN();
    void FromN();
    void Print(OutMux &);

private:
    void DumpTimeStats(OutMux &);
};

#pragma pack(pop)
