#include "PunchCard.hpp"
#include "ErrorCode.hpp"
#include <algorithm>
#include <cstring>

namespace AOP {

PunchCard::PunchCard(IMifare *mifare, IMifare::KeyT key, ICallback *callback)
    : _mifare{mifare}
    , _key{std::move(key)}
    , _callback{callback}
{
}

ErrorCode PunchCard::Punch(AOP::Punch punch)
{
    // 1. read card id
    auto headerSector = _mifare->BlockToSector(INDEX_KEY_BLOCK);
    if (auto res = _Authenticate(headerSector))
        return res;
    uint8_t header[IMifare::BLOCK_SIZE + 2];  // need at least 18 bytes +crc
    uint8_t headerSize = sizeof(header);
    if (auto res = _mifare->ReadBlock(INDEX_KEY_BLOCK, header, headerSize))
        return res;
    uint16_t card_id = static_cast<uint16_t>(header[ID_OFFSET]) | (static_cast<uint16_t>(header[ID_OFFSET + 1]) << 8);
    uint8_t startSector = header[SECTOR_OFFSET];

    if (card_id == SERVICE_CARD)
        return ErrorCode::SERVICE_CARD;

    auto headerStatus = _RecoverHeader(startSector, header);
    if (headerStatus.error)
        return headerStatus.error;

    // 5. calculate the offset in the header
    // If this is a debug card, clear all the previous punches
    if (card_id == DEBUG_CARD) {
        memset(header, 0xff, IMifare::BLOCK_SIZE);
        header[0] = 0;
    }
    uint8_t count = header[0];
    uint8_t offsetInBlock = count % PUNCHES_PER_BLOCK;

    //   a. check the station is different and not the start station.
    // allow punching the start station many times because the index is reset

    int prevStationId = !count
                        ? -1
                        : Punch::GetStation(header, STATION_OFFSET + (count - 1) % PUNCHES_PER_BLOCK);

    if (punch.GetStation() != START_STATION && prevStationId == punch.GetStation()) {
        if (_callback)
            _callback->OnCardId(card_id);
        // If the previous punch hasn't been confirmed (header2 succeeded, header1 failed), it can
        // still be recovered from the header2. Confirm it now, it isn't a duplicate.
        return headerStatus.status == HeaderStatus::UNCONFIRMED ? ErrorCode::OK : ErrorCode::DUPLICATE_PUNCH;
    }

    if (count == GetMaxPunches()) {
        return ErrorCode::CARD_IS_FULL;
    }

    bool rewriteLastRecord = punch.GetStation() == START_STATION && prevStationId == punch.GetStation();
    if (rewriteLastRecord) {
        // Don't duplicate start punches
        --count;
    } else {
        // 6. if the offset is 4, store the completed row to the proper block
        if (count != 0 && !offsetInBlock) {
            auto block = _GetPunchBlock(count - PUNCHES_PER_BLOCK, startSector);
            if (auto res = _Authenticate(_mifare->BlockToSector(block)))
                return res;
            if (auto res = _mifare->WriteBlock(block, header, IMifare::BLOCK_SIZE))
                return res;
            memset(header + STATION_OFFSET, 0xff, IMifare::BLOCK_SIZE - STATION_OFFSET);
        }

        ++header[COUNT_OFFSET];
    }

    // 7. add data to the header
    uint8_t blockOffset = count % PUNCHES_PER_BLOCK;
    punch.SerializeStation(header, STATION_OFFSET + blockOffset);
    if (!blockOffset) {
        // Store full timestamp for the first punch in the block
        punch.SerializeTimestamp(header, TIME1_OFFSET);
    } else {
        // Store two-byte difference from the first punch timestamp in the block
        auto timestamp0 = Punch::GetTimestamp(header, TIME1_OFFSET);
        punch.SerializeTimestamp(header, TIME2_OFFSET + (blockOffset - 1) * 2, timestamp0);
    }

    // 8. write header 2
    auto headerBlock2 = startSector * IMifare::BLOCKS_PER_SECTOR + HEADER_BLOCK2;
    if (auto res = _Authenticate(startSector))
        return res;
    if (auto res = _mifare->WriteBlock(headerBlock2, header, IMifare::BLOCK_SIZE))
        return res;

    // 9. write header 1
    auto headerBlock1 = startSector * IMifare::BLOCKS_PER_SECTOR + HEADER_BLOCK1;
    if (auto res = _Authenticate(startSector))
        return res;
    if (auto res = _mifare->WriteBlock(headerBlock1, header, IMifare::BLOCK_SIZE))
        return res;

    if (card_id == DEBUG_CARD && _callback) {
        // Write debug info to the card
        auto info = _callback->GetDebugInfo();
        auto [res, offset] = _WriteString((startSector + 1) % IMifare::SECTOR_COUNT * 4, info);
        _callback->ConfirmDebugInfo(offset);
        if (res)
            return res;
    }

    if (_callback)
        _callback->OnCardId(card_id);

    return card_id == DEBUG_CARD ? ErrorCode::DEBUG_CARD : ErrorCode::OK;
}

uint8_t PunchCard::_ClearPunches(uint8_t startSector)
{
    if (auto res = _Authenticate(startSector))
        return res;
    uint8_t headerBlock1 = startSector * IMifare::BLOCKS_PER_SECTOR + HEADER_BLOCK1;
    uint8_t headerBlock2 = startSector * IMifare::BLOCKS_PER_SECTOR + HEADER_BLOCK2;
    uint8_t header[IMifare::BLOCK_SIZE + 2];
    memset(header, 0xff, IMifare::BLOCK_SIZE);
    header[0] = 0;
    if (auto res = _mifare->WriteBlock(headerBlock2, header, IMifare::BLOCK_SIZE))
        return res;
    if (auto res = _mifare->WriteBlock(headerBlock1, header, IMifare::BLOCK_SIZE))
        return res;
    return 0;
}

ErrorCode PunchCard::Format(std::optional<uint16_t> id, const KeysT &keysToTry)
{
    KeysT goodKeys;
    if (auto res = _PickKeysToSectors(keysToTry, goodKeys)) {
        return res;
    }

    for (int sector = 0; sector < _mifare->SECTOR_COUNT; ++sector) {
        if (auto res = _mifare->AuthenticateSectorWithKeyA(sector, goodKeys[sector].data())) {
            return res;
        }
        _auth_sector = sector;
        uint8_t blockIndex = IMifare::BLOCKS_PER_SECTOR * (sector + 1) - 1;
        uint8_t trailer[IMifare::BLOCK_SIZE + 2];
        uint8_t dataSize = sizeof(trailer);
        if (auto res = _mifare->ReadBlock(blockIndex, trailer, dataSize)) {
            return res;
        }
        // Avoid overwriting index blocks if possible (spare some write calls).
        if (memcmp(trailer, _key.data(), IMifare::KEY_SIZE) || memcmp(trailer + IMifare::KEY_SIZE, IMifare::ACCESS_BITS, IMifare::ACCESS_BITS_SIZE)) {
            memcpy(trailer, _key.data(), IMifare::KEY_SIZE);
            // Restore default access bits to use KeyB for data
            memcpy(trailer + IMifare::KEY_SIZE, IMifare::ACCESS_BITS, IMifare::ACCESS_BITS_SIZE);
            if (auto res = _mifare->WriteBlock(blockIndex, trailer, IMifare::BLOCK_SIZE)) {
                return res;
            }
        }
    }

    auto headerSector = _mifare->BlockToSector(INDEX_KEY_BLOCK);
    if (auto res = _Authenticate(headerSector)) {
        return res;
    }
    uint8_t header[IMifare::BLOCK_SIZE + 2];  // need at least 18 bytes +crc
    uint8_t headerSize = sizeof(header);
    if (auto res = _mifare->ReadBlock(INDEX_KEY_BLOCK, header, headerSize)) {
        return res;
    }

    uint16_t card_id = static_cast<uint16_t>(header[ID_OFFSET]) | (static_cast<uint16_t>(header[ID_OFFSET + 1]) << 8);
    uint8_t startSector = header[SECTOR_OFFSET];
    uint8_t prevStartSector = header[PREV_SECTOR_OFFSET];
    if (id != DEBUG_CARD && 0 < startSector && startSector <= _mifare->SECTOR_COUNT) {
        auto headerStatus = _RecoverHeader(startSector, header);
        if (headerStatus.error == ErrorCode::DATA_CORRUPTED) {
            startSector = prevStartSector = 1;
        } else if (headerStatus.error != ErrorCode::OK) {
            return headerStatus.error;
        } else {
            // Determine the next available sector to keep all the punches from the previous run.
            uint8_t count = header[0];
            if (count != 0) {
                prevStartSector = startSector;
                int occupied = count < 5 ? 0 : (count - 1) / PUNCHES_PER_BLOCK;

                auto nextSector = [](uint8_t s) {
                    // Skip sector 0
                    return (s + 1 == IMifare::SECTOR_COUNT) ? 1 : s + 1;
                };

                auto findFreeSector = [=](int occupied) {
                    uint8_t sector = nextSector(startSector);

                    while (occupied >= 3) {
                        occupied -= 3;
                        sector = nextSector(sector);
                    }

                    if (occupied > 1)
                        sector = nextSector(sector);

                    return sector;
                };

                startSector = findFreeSector(occupied);
            }
        }
    } else {
        startSector = prevStartSector = 1;
    }

    auto writeSector = [&](uint8_t sector) -> ErrorCode {
        if (auto res = _Authenticate(sector))
            return res;

        uint8_t blockIndex = IMifare::BLOCKS_PER_SECTOR * (sector + 1) - 1;
        uint8_t trailer[IMifare::BLOCK_SIZE + 2];
        uint8_t dataSize = sizeof(trailer);
        if (auto res = _mifare->ReadBlock(blockIndex, trailer, dataSize)) {
            return res;
        }

        // The key can't be read back, so write it again
        memcpy(trailer, _key.data(), IMifare::KEY_SIZE);
        // Write card ID to KeyB
        if (id.has_value())
            card_id = id.value();
        trailer[ID_OFFSET] = card_id & 0xff;
        trailer[ID_OFFSET + 1] = (card_id >> 8) & 0xff;
        trailer[SECTOR_OFFSET] = startSector;
        trailer[PREV_SECTOR_OFFSET] = prevStartSector;

        if (auto res = _mifare->WriteBlock(blockIndex, trailer, IMifare::BLOCK_SIZE)) {
            return res;
        }
        return ErrorCode::OK;
    };

    if (auto res = writeSector(startSector)) {
        return res;
    }
    if (auto res = writeSector(INDEX_SECTOR)) {
        return res;
    }

    if (auto res = _ClearPunches(startSector)) {
        return res;
    }

    return ErrorCode::OK;
}

ErrorCode PunchCard::_PickKeysToSectors(const KeysT &keysToTry, KeysT &goodKeys)
{
    goodKeys.clear();

    for (int sector = 0; sector < _mifare->SECTOR_COUNT; ++sector) {
        // Try the previous sector's key first for better luck
        if (sector > 0 && !_mifare->AuthenticateSectorWithKeyA(sector, goodKeys.back().data())) {
            goodKeys.push_back(goodKeys.back());
        } else if (!_mifare->AuthenticateSectorWithKeyA(sector, IMifare::KEY_DEFAULT.data())) {
            goodKeys.push_back(IMifare::KEY_DEFAULT);
        } else if (!_mifare->AuthenticateSectorWithKeyA(sector, _key.data())) {
            goodKeys.push_back(_key);
        } else {
            auto it = std::find_if(keysToTry.begin(), keysToTry.end(), [this, sector](const auto &key) {
                return !_mifare->AuthenticateSectorWithKeyA(sector, key.data());
            });
            if (it == keysToTry.end())
                return ErrorCode::FAILED_AUTH;
            goodKeys.push_back(*it);
        }
    }

    return ErrorCode::OK;
}

ErrorCode PunchCard::ReadOut(CardReadOut &readOut)
{
    MarkedBlocksT markedBlocks;
    markedBlocks.set(INDEX_KEY_BLOCK);

    // 1. read start sector
    auto headerSector = _mifare->BlockToSector(INDEX_KEY_BLOCK);
    if (auto res = _Authenticate(headerSector))
        return res;
    uint8_t header[IMifare::BLOCK_SIZE + 2];  // need at least 18 bytes +crc
    uint8_t headerSize = sizeof(header);
    if (auto res = _mifare->ReadBlock(INDEX_KEY_BLOCK, header, headerSize))
        return res;
    uint8_t startSector = header[SECTOR_OFFSET];

    uint8_t nextSector{};
    if (auto res = _ReadOutRun(startSector, readOut, nextSector, markedBlocks)) {
        return res;
    }

    // Read debug info if it was the debug card
    if (readOut.cardId == DEBUG_CARD && _callback) {
        auto [res, debugInfo] = _ReadString((startSector + 1) % IMifare::SECTOR_COUNT * 4);
        if (res)
            return res;
        _callback->SetDebugInfo(debugInfo);
    }

    return 0;
}

ErrorCode PunchCard::ReadOut(int count, std::vector<CardReadOut> &out)
{
    if (count == 0)
        count = 100;

    MarkedBlocksT markedBlocks;
    markedBlocks.set(INDEX_KEY_BLOCK);

    // 1. read start sector
    auto headerSector = _mifare->BlockToSector(INDEX_KEY_BLOCK);
    if (auto res = _Authenticate(headerSector))
        return res;
    uint8_t header[IMifare::BLOCK_SIZE + 2];  // need at least 18 bytes +crc
    uint8_t headerSize = sizeof(header);
    if (auto res = _mifare->ReadBlock(INDEX_KEY_BLOCK, header, headerSize))
        return res;
    uint8_t startSector = header[SECTOR_OFFSET];

    for (uint8_t curSector = startSector, nextSector; count-- > 0; curSector = nextSector) {
        CardReadOut readOut;

        if (auto res = _ReadOutRun(curSector, readOut, nextSector, markedBlocks)) {
            return res == ErrorCode::DATA_CORRUPTED && !out.empty() ? ErrorCode::OK : res;
        }
        //std::cout << "curSector=" << (int)curSector << " nextSector=" << (int)nextSector << " cardId=" << readOut.cardId << " count=" << readOut.punches.size() << " blocks=" << markedBlocks << std::endl;

        out.push_back(std::move(readOut));

        if (1 > nextSector || nextSector >= IMifare::SECTOR_COUNT || nextSector == curSector)
            break;
    }

    // Read debug info if it was the debug card
    if (out.size() == 1 && out[0].cardId == DEBUG_CARD && _callback) {
        auto [res, debugInfo] = _ReadString((startSector + 1) % IMifare::SECTOR_COUNT * 4);
        if (res)
            return res;
        _callback->SetDebugInfo(debugInfo);
    }

    return ErrorCode::OK;
}

ErrorCode PunchCard::_ReadOutRun(uint8_t startSector, CardReadOut &readOut, uint8_t &nextSector, MarkedBlocksT &markedBlocks)
{
    auto checkAndMarkBlock = [&](uint8_t block) {
        if (markedBlocks.test(block)) {
            nextSector = startSector;
            readOut.punches.clear();
            return false;
        }
        markedBlocks.set(block);
        return true;
    };

    // 1. read card id
    if (auto res = _Authenticate(startSector))
        return res;
    uint8_t header[IMifare::BLOCK_SIZE + 2];  // need at least 18 bytes +crc
    uint8_t headerSize = sizeof(header);
    uint8_t headerBlock = startSector * IMifare::BLOCKS_PER_SECTOR + INDEX_KEY_BLOCK;
    if (!checkAndMarkBlock(headerBlock))
        return ErrorCode::DATA_CORRUPTED;
    if (auto res = _mifare->ReadBlock(headerBlock, header, headerSize))
        return res;
    readOut.cardId = static_cast<uint16_t>(header[ID_OFFSET]) | (static_cast<uint16_t>(header[ID_OFFSET + 1]) << 8);
    nextSector = header[PREV_SECTOR_OFFSET];

    // 2. Recover the header
    if (!checkAndMarkBlock(startSector * IMifare::BLOCKS_PER_SECTOR + HEADER_BLOCK1)
        || !checkAndMarkBlock(startSector * IMifare::BLOCKS_PER_SECTOR + HEADER_BLOCK2)) {
        return ErrorCode::DATA_CORRUPTED;
    }
    auto headerStatus = _RecoverHeader(startSector, header);
    if (headerStatus.error)
        return headerStatus.error;
    uint8_t count = header[COUNT_OFFSET];

    // 5. loop over the punches
    auto &punches = readOut.punches;
    punches.clear();
    if (count > 0) {
        punches.reserve(count);
        uint8_t tail = count % PUNCHES_PER_BLOCK;
        if (tail == 0) {
            tail = PUNCHES_PER_BLOCK;
        }
        uint8_t wholeBlocks = (count - tail) / PUNCHES_PER_BLOCK;
        for (int i = 0; i < wholeBlocks; ++i) {
            uint8_t block = _GetPunchBlock(i * PUNCHES_PER_BLOCK, startSector);
            if (!checkAndMarkBlock(block))
                return ErrorCode::DATA_CORRUPTED;
            if (auto res = _Authenticate(_mifare->BlockToSector(block)))
                return res;
            uint8_t data[IMifare::BLOCK_SIZE + 2];  // need at least 18 bytes +crc
            uint8_t dataSize = sizeof(data);
            if (auto res = _mifare->ReadBlock(block, data, dataSize))
                return res;
            _ReadPunchesFromBlock(PUNCHES_PER_BLOCK, data, punches);
        }
        _ReadPunchesFromBlock(tail, header, punches);
    }

    return ErrorCode::OK;
}

void PunchCard::_ReadPunchesFromBlock(uint8_t count, const uint8_t *data, PunchesT &punches)
{
    uint32_t timestamp0 = 0;
    for (uint8_t offset = 0; offset != count; ++offset) {
        uint8_t stationId = Punch::GetStation(data, STATION_OFFSET + offset);
        if (!offset) {
            timestamp0 = Punch::GetTimestamp(data, TIME1_OFFSET);
            punches.emplace_back(stationId, timestamp0);
        } else {
            auto timestamp = Punch::GetTimestamp(data, TIME2_OFFSET + 2 * (offset - 1), timestamp0);
            punches.emplace_back(stationId, timestamp);
        }
    }
}

uint8_t PunchCard::_Authenticate(uint8_t sector)
{
    if (sector != _auth_sector) {
        if (auto res = _mifare->AuthenticateSectorWithKeyA(sector, _key.data()))
            return res;
        _auth_sector = sector;
    }
    return 0;
}

PunchCard::HeaderStatus PunchCard::_RecoverHeader(uint8_t startSector, uint8_t *header)
{
    uint8_t headerBlock1 = startSector * IMifare::BLOCKS_PER_SECTOR + HEADER_BLOCK1;
    uint8_t headerBlock2 = startSector * IMifare::BLOCKS_PER_SECTOR + HEADER_BLOCK2;

    // 2. read header 1
    if (auto res = _Authenticate(startSector))
        return {res};

    uint8_t header1[IMifare::BLOCK_SIZE + 2];
    uint8_t header1Size = sizeof(header1);
    if (uint8_t res = _mifare->ReadBlock(headerBlock1, header1, header1Size))
        return {res};

    // 3. read header 2
    uint8_t header2[IMifare::BLOCK_SIZE + 2];
    uint8_t header2Size = sizeof(header2);
    if (uint8_t res = _mifare->ReadBlock(headerBlock2, header2, header2Size))
        return {res};

    // 4. decide the right one
    // 4.1 write the missing one back
    uint8_t header1IsOk = header1[0] != 0xff;
    uint8_t header2IsOk = header2[0] != 0xff;
    if (!header1IsOk && !header2IsOk) {
        return {ErrorCode::DATA_CORRUPTED};
    }
    // Header2 is written first, header1 is written second.
    // If there's just header2, it contains an unconfirmed punch.
    // If there's header1, there should also be header2 because it was written first.
    if (header1IsOk) {
        memcpy(header, header1, IMifare::BLOCK_SIZE);
        // Store the chosen copy to the other header block if required
        if (header1[0] != header2[0]) {
            if (auto res = _mifare->WriteBlock(headerBlock2, header1, IMifare::BLOCK_SIZE))
                return {res};
        }
    } else {
        memcpy(header, header2, IMifare::BLOCK_SIZE);
        // Store the chosen copy to the other header block if required
        if (header1[0] != header2[0]) {
            if (auto res = _mifare->WriteBlock(headerBlock1, header2, IMifare::BLOCK_SIZE))
                return {res};
            return {ErrorCode::OK, HeaderStatus::UNCONFIRMED};
        }
    }
    return {ErrorCode::OK, HeaderStatus::CONFIRMED};
}

uint8_t PunchCard::_GetPunchBlock(uint8_t index, uint8_t startSector)
{
    uint8_t sector = (index / PUNCHES_PER_SECTOR + startSector + 1);
    auto sectorOffset = index % PUNCHES_PER_SECTOR / PUNCHES_PER_BLOCK;
    if (sector >= IMifare::SECTOR_COUNT) {
        sector -= IMifare::SECTOR_COUNT;
        // Block 0 isn't writable, shift everything down.
        if (++sectorOffset == IMifare::BLOCKS_PER_SECTOR - 1) {
            sectorOffset = 0;
            ++sector;
        }
    }
    return sector * IMifare::BLOCKS_PER_SECTOR + sectorOffset;
}

std::pair<uint8_t, size_t>
PunchCard::_WriteString(uint8_t startBlock, const std::string &str)
{
    size_t offset = 0;
    // Write into the consequent blocks starting from the start block.
    // We can't write into the block 0 and the key blocks.
    uint8_t n = (IMifare::SECTOR_COUNT - 1) * IMifare::BLOCKS_PER_SECTOR - 1;
    for (uint8_t block = startBlock, i = 0; i < n; ++block, ++i) {

        // The first block is not writable
        if (block == 0)
            continue;

        // Skip sector trailers (block 3,7,11,...)
        if ((block % IMifare::BLOCKS_PER_SECTOR) == (IMifare::BLOCKS_PER_SECTOR - 1)) {
            continue;
        }

        size_t remaining = str.size() - offset;
        if (!remaining) {
            return {ErrorCode::OK, offset};
        }

        size_t toCopy = std::min<size_t>(IMifare::BLOCK_SIZE, remaining);

        uint8_t sector = _mifare->BlockToSector(block);
        if (auto res = _Authenticate(sector))
            return {res, offset};

        uint8_t buffer[IMifare::BLOCK_SIZE + 2] = {0};
        memcpy(buffer, str.data() + offset, toCopy);

        if (auto res = _mifare->WriteBlock(block, buffer, IMifare::BLOCK_SIZE)) {
            return {res, offset};
        }

        offset += toCopy;
    }

    return {ErrorCode::OK, offset};
}

std::pair<uint8_t, std::string>
PunchCard::_ReadString(uint8_t startBlock)
{
    std::string result;

    uint8_t buffer[IMifare::BLOCK_SIZE + 2];

    auto readBlock = [&](uint8_t block) -> uint8_t {
        uint8_t sector = _mifare->BlockToSector(block);
        if (auto res = _Authenticate(sector))
            return res;
        uint8_t bufferSize = sizeof(buffer);
        return _mifare->ReadBlock(block, buffer, bufferSize);
    };

    // Read first data block.
    if (auto res = readBlock(startBlock))
        return {res, {}};

    uint16_t totalSize;
    memcpy(&totalSize, buffer, sizeof(totalSize));

    if (totalSize < sizeof(totalSize))
        return {ErrorCode::DATA_CORRUPTED, {}};

    result.reserve(totalSize);

    uint8_t n = (IMifare::SECTOR_COUNT - 1) * IMifare::BLOCKS_PER_SECTOR - 1;

    for (uint8_t block = startBlock, i = 0; i < n && result.size() < totalSize; ++block, ++i) {

        if (block == 0)
            continue;

        if ((block % IMifare::BLOCKS_PER_SECTOR) == (IMifare::BLOCKS_PER_SECTOR - 1))
            continue;

        if (block != startBlock) {
            if (auto res = readBlock(block))
                return {res, {}};
        }

        size_t toCopy = std::min<size_t>(IMifare::BLOCK_SIZE, totalSize - result.size());
        result.append(reinterpret_cast<char *>(buffer), toCopy);
    }

    if (result.size() != totalSize)
        return {ErrorCode::DATA_CORRUPTED, {}};

    return {ErrorCode::OK, std::move(result)};
}

}  // namespace AOP;
