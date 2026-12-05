#pragma once

#include "Punch.hpp"
#include "IMifare.hpp"
#include "ErrorCode.hpp"

#include <bitset>
#include <vector>
#include <string>
#include <optional>

namespace AOP {

class PunchCard
{
public:
    static constexpr const uint8_t CLEAR_STATION = 0;
    static constexpr const uint8_t CHECK_STATION = 1;
    static constexpr const uint8_t START_STATION = 10;
    static constexpr const uint8_t FINISH_STATION = 255;

    static constexpr const uint16_t SERVICE_CARD = 0;
    static constexpr const uint16_t DEBUG_CARD = 0xffff;

    // Keep in sync with Android's Puncher
    //
    // WAL sector is chosen randomly during card formatting.
    // It's written to the KEY_B together with the card number.
    //
    // 0     | 1     | 2     | 3     | 4     | 5     |
    // ID_LO | ID_HI | WAL_S | --    | --    | --    |
    //
    // WAL format: 4 most recent punches in a block
    // The count field is only applicable to the WAL blocks, it's ignored when the record
    // is archived to the storage area.
    //
    // 0     | 1     | 2     | 3     | 4     | 5     | 6     | 7     | 8     | 9     | A     | B     | C     | D     | E     | F     |
    // CNT   | ID1   | ID2   | ID3   | ID4   | TIMESTAMP1 (LE)       | DT2 (LE)      | DT3 (LE)      | DT4 (LE)      | --    | --    |
    //
    // The storage area follows WAL (subsequent sectors) and contains copies of WAL
    // records when they became full.

    static constexpr auto INDEX_SECTOR = 0;
    static constexpr auto HEADER_BLOCK1 = 1;
    static constexpr auto HEADER_BLOCK2 = 2;
    static constexpr auto INDEX_KEY_BLOCK = 3;

    // ID is written into KeyB
    static constexpr auto ID_OFFSET = 10;
    static constexpr auto SECTOR_OFFSET = 12;
    static constexpr auto PREV_SECTOR_OFFSET = 13;

    static constexpr auto PUNCHES_PER_BLOCK = 4;
    static constexpr auto PUNCHES_PER_SECTOR = PUNCHES_PER_BLOCK * 3;

    static constexpr auto COUNT_OFFSET = 0;
    static constexpr auto STATION_OFFSET = 1;
    static constexpr auto TIME1_OFFSET = 5;
    static constexpr auto TIME2_OFFSET = 8;

    static constexpr const auto TIMESTAMP_OFFSET = 3;
    static constexpr const auto XOR_OFFSET = 7;
    static constexpr const auto INDEX_OFFSET = 8;

public:
    struct ICallback
    {
        // Notify about the card ID when punched successfully
        virtual void OnCardId(uint16_t card) = 0;
        virtual std::string GetDebugInfo() { return ""; }
        virtual void ConfirmDebugInfo(size_t) { }
        virtual void SetDebugInfo(const std::string &) { }
    };

    static int GetMaxPunches()
    {
        // Beyond control blocks, the block 0 isn't usable (manufacturer data) and one is used for WAL duplication
        return (IMifare::BLOCK_COUNT / 4 * 3 - 2) * PUNCHES_PER_BLOCK;
    }

    PunchCard(IMifare *, IMifare::KeyT key, ICallback *callback = nullptr);

    // Punch a card with the given information about station and timestamp
    ErrorCode Punch(Punch punch);

    using KeysT = std::vector<IMifare::KeyT>;
    // If id isn't given, the previous id is kept (the card is cleared)
    ErrorCode Format(std::optional<uint16_t> id, const KeysT& keysToTry);

    using PunchesT = std::vector<AOP::Punch>;
    struct CardReadOut
    {
        uint16_t cardId;
        PunchesT punches;
    };
    ErrorCode ReadOut(CardReadOut &);

    ErrorCode ReadOut(int count, std::vector<CardReadOut> &);

private:
    IMifare *_mifare;
    IMifare::KeyT _key;
    ICallback *_callback;
    uint8_t _auth_sector = 0xff;

    uint8_t _Authenticate(uint8_t sector);
    uint8_t _ClearPunches(uint8_t startSector);

    struct HeaderStatus
    {
        uint8_t error;
        enum EStatus: uint8_t
        {
            UNK = 0,        // Unknown
            CONFIRMED,      // The last punch was confirmed
            UNCONFIRMED,    // The last punch wasn't confirmed (only header2, header1 failed)
        } status = UNK;

        HeaderStatus(uint8_t error, EStatus status = UNK)
            : error{error}
            , status{status}
        {
        }
    };
    HeaderStatus _RecoverHeader(uint8_t startSector, uint8_t *header);

    struct _Address
    {
        uint8_t block;
        uint8_t offset;
    };
    _Address _GetPunchAddr(uint8_t index);
    uint8_t _GetPunchBlock(uint8_t index, uint8_t startSector);
    std::pair<uint8_t, size_t> _WriteString(uint8_t startBlock, const std::string &str);
    std::pair<uint8_t, std::string> _ReadString(uint8_t startBlock);
    ErrorCode _PickKeysToSectors(const KeysT &keysToTry, KeysT &goodKeys);
    void _ReadPunchesFromBlock(uint8_t count, const uint8_t *data, PunchesT &);

    // Mark read blocks to detect punches overlap (history overwrite).
    using MarkedBlocksT = std::bitset<IMifare::BLOCK_COUNT>;
    ErrorCode _ReadOutRun(uint8_t startSector, CardReadOut &, uint8_t &nextSector, MarkedBlocksT &);
};

} //namespace AOP;
