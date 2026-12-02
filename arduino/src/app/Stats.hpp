#pragma once

#include "OperationMode.hpp"
#include "hal/platform.hpp"
#include <cstdint>
#include <cstddef>

class OutMux;

class Stats
    : public HAL::Platform::BootLog
{
public:
    uint8_t version = 0;
    uint32_t timeStats[static_cast<size_t>(OperationMode::Count)];

    void Print(OutMux &);

private:
    void DumpTimeStats(OutMux &);
};
