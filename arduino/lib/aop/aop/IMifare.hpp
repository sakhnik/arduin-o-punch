#pragma once

#include <cstdint>
#include <array>

namespace AOP {

struct IMifare
{
    static constexpr uint8_t BLOCK_SIZE = 16;
    static constexpr uint8_t BLOCKS_PER_SECTOR = 4;
    static constexpr uint8_t SECTOR_COUNT = 16;
    static constexpr uint8_t BLOCK_COUNT = SECTOR_COUNT * BLOCKS_PER_SECTOR;

    static constexpr uint8_t KEY_SIZE = 6;
    using KeyT = std::array<uint8_t, KEY_SIZE>;
    static constexpr const KeyT KEY_DEFAULT = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    // Default access bits that allow using KeyB for data
    static constexpr uint8_t ACCESS_BITS_SIZE = 3;
    static constexpr const uint8_t ACCESS_BITS[ACCESS_BITS_SIZE] = {0xff, 0x07, 0x80};

    virtual ~IMifare() {}
    virtual uint8_t BlockToSector(uint8_t block) const = 0;
    virtual uint8_t AuthenticateSectorWithKeyA(uint8_t sector, const uint8_t *key) = 0;
    virtual uint8_t ReadBlock(uint8_t block, uint8_t *data, uint8_t &dataSize) = 0;
    virtual uint8_t WriteBlock(uint8_t block, const uint8_t *data, uint8_t dataSize) = 0;
};

} //namespace AOP;
