#include "Puncher.hpp"
#include "Settings.hpp"
#include "aop/IMifare.hpp"
#include "aop/PunchCard.hpp"
#include "Buzzer.hpp"
#include "Operation.hpp"
#include "OutMux.hpp"
#include "hal/time.hpp"
#include "defs.h"

#ifdef ESP32
#include <MFRC522v2.h>
#include <MFRC522DriverSPI.h>
#include <MFRC522DriverPinSimple.h>
#endif //ESP32
#include <endian.h>

//#define LOGGER
#ifdef LOGGER
#include "Logger.h"
#endif

namespace {

#ifdef ESP32
MFRC522DriverPinSimple ss_pin = SPI_SS;
MFRC522DriverSPI driver{ss_pin}; // Create SPI driver.
MFRC522 mfrc522{driver};  // Create MFRC522 instance.
#endif //ESP32
unsigned long lastPunchTimeMs = 0;

} //namespace;

Puncher::Puncher(Settings &settings, Operation &operation, Buzzer &buzzer, OutMux &outMux)
    : _settings{settings}
    , _operation{operation}
    , _buzzer{buzzer}
    , _outMux{outMux}
{
}

int Puncher::Setup()
{
#ifdef ESP32
    SPI.begin(SPI_SCK, SPI_MISO, SPI_MOSI, SPI_SS);
    mfrc522.PCD_Init();  // Init MFRC522 board.

    bool signalled = false;
    while (true) {
        // Test MFRC522 connectivity
        byte version = driver.PCD_ReadRegister(MFRC522Constants::VersionReg);
        Serial.printf("MFRC522 version=0x%02x\n", (int)version);
        if (version != 0x00 && version != 0xff) {
            return 0;
        }

        if (!signalled) {
            signalled = true;
            _buzzer.SignalMFRCFail();
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
#endif //ESP32

    return 0;
}

namespace {

#ifdef LOGGER
Logger logger;
#endif

struct MifareClassic : AOP::IMifare
{
    uint8_t BlockToSector(uint8_t block) const override
    {
        return block / 4;
    }

    uint8_t AuthenticateSectorWithKeyA(uint8_t sector, const uint8_t *key) override
    {
#ifdef LOGGER
        logger.Out("A");
        logger.Out(sector);
        logger.Out("\r\n");
#endif
#ifdef ESP32
        auto firstBlock = sector * 4;
        auto status = mfrc522.PCD_Authenticate(
                          MFRC522Constants::PICC_Command::PICC_CMD_MF_AUTH_KEY_A,
                          firstBlock,
                          (MFRC522Constants::MIFARE_Key *)key,
                          &mfrc522.uid
                      );
        if (status != MFRC522Constants::StatusCode::STATUS_OK) {
            //Serial.print(F("Auth failed: "));
            //Serial.println(static_cast<int>(status));
            // When the authentication fails, timeout happens and the card isn't available anymore.
            mfrc522.PICC_HaltA();
            mfrc522.PCD_StopCrypto1();

            // Re-select card
            if (!mfrc522.PICC_IsNewCardPresent() ||
                !mfrc522.PICC_ReadCardSerial()) {
                Serial.println("Card lost");
            }
        }
        return status;
#else
        return 0;
#endif
    }

    uint8_t ReadBlock(uint8_t block, uint8_t *data, uint8_t &dataSize) override
    {
#ifdef LOGGER
        logger.Out("R");
        logger.Out(block);
        logger.Out(" ");
#endif
#ifdef ESP32
        auto status = mfrc522.MIFARE_Read(block, data, &dataSize);
        if (status) {
            Serial.print(F("Read failed: "));
            Serial.println(static_cast<int>(status));
        } else {
#ifdef LOGGER
            logger.Out(data, 16);
#endif
        }
#ifdef LOGGER
        logger.Out("\r\n");
#endif
        return status;
#else
        return 0;
#endif
    }

    uint8_t WriteBlock(uint8_t block, const uint8_t *data, uint8_t dataSize) override
    {
#ifdef LOGGER
        logger.Out("W");
        logger.Out(block);
        logger.Out(" ");
        logger.Out(data, 16);
        logger.Out("\r\n");
#endif
#ifdef ESP32
        auto status = mfrc522.MIFARE_Write(block, const_cast<uint8_t *>(data), IMifare::BLOCK_SIZE);
        if (status) {
            Serial.print(F("Write failed: "));
            Serial.println(static_cast<int>(status));
        }
        return status;
#else
        return 0;
#endif
    }
};

} //namespace;

ErrorCode Puncher::Punch()
{
    // Soft reset the RFID chip periodically when the buzzer is silent to avoid distraction
    static int loopCount = 0;
    if (++loopCount > 100 && _buzzer.IsIdle()) {
        loopCount = 0;
#ifdef ESP32
        mfrc522.PCD_Reset();
        mfrc522.PCD_Init();
#endif
    }

    auto getInhibitTimeMs = [this]() {
        switch (_settings.GetActiveCardMode()) {
        case Settings::CardMode::Punch:
            break;
        case Settings::CardMode::ReadOut:
        case Settings::CardMode::Format:
            return 2000;
        }
        return 0;
    };

    // Throttle card processing when formatting and reading out
    auto now = HAL::Millis();
    if (now - lastPunchTimeMs < getInhibitTimeMs()) {
        return ErrorCode::NO_CARD;
    }

#ifdef ESP32
    // Reset the loop if no new card present on the sensor/reader. This saves the entire process when idle.
    if (!mfrc522.PICC_IsNewCardPresent()) {
        return ErrorCode::NO_CARD;
    }

    // Select one of the cards.
    if (!mfrc522.PICC_ReadCardSerial()) {
        return ErrorCode::NO_SERIAL;
    }

    if (MFRC522Constants::PICC_TYPE_MIFARE_1K != mfrc522.PICC_GetType(mfrc522.uid.sak)) {
        mfrc522.PICC_HaltA();
        return ErrorCode::WRONG_CARD;
    }
#else
    return ErrorCode::NO_CARD;
#endif

    ErrorCode res = ErrorCode::OK;

    switch (_settings.GetActiveCardMode()) {
    case Settings::CardMode::Punch:
        res = DoPunch();
        break;
    case Settings::CardMode::ReadOut:
        res = DoReadOut();
        break;
    case Settings::CardMode::Format:
        res = DoFormat();
        break;
    }

#ifdef ESP32
    mfrc522.PICC_HaltA();
    mfrc522.PCD_StopCrypto1();
#endif

    if (res == ErrorCode::OK) {
        lastPunchTimeMs = now;
    }

    return res;
}

void Puncher::AntennaOn()
{
#ifdef ESP32
    mfrc522.PCD_AntennaOn();
#endif
}

void Puncher::AntennaOff()
{
#ifdef ESP32
    mfrc522.PCD_AntennaOff();
#endif
}

ErrorCode Puncher::DoPunch()
{
#ifdef LOGGER
    logger.Clear();
    Serial.println(F("----"));
#endif

    struct Callback : AOP::PunchCard::ICallback
    {
        Operation &operation;
        uint16_t card_id{};

        Callback(Operation &operation)
            : operation{operation}
        {
        }

        void OnCardId(uint16_t card_id) override
        {
            this->card_id = card_id;
        }

        std::string GetDebugInfo() override
        {
            auto stats = operation.GetStats();
            stats.ToN();
            return std::string(reinterpret_cast<const char *>(&stats), sizeof(Stats));
        }

        void ConfirmDebugInfo(size_t) override
        {
        }
    } callback{_operation};

    MifareClassic mifareClassic;
    AOP::PunchCard punchCard{&mifareClassic, _settings.GetKey(), &callback};
    uint32_t timestamp = _settings.GetClock(nullptr) / 1000;
    AOP::Punch punch{_settings.GetId(), timestamp};
    auto res = punchCard.Punch(punch);
    if (res == ErrorCode::OK) {
        // If the punch was successful, record the card id.
        _settings.GetRecorder().Record(callback.card_id, timestamp);
    }
    // The station could be configured to clear a card
    //auto res = punchCard.Clear();
    OUT.Print(F("Punch: "));
    OUT.Print(res.ToStr());
    if (res == ErrorCode::OK || res == ErrorCode::DUPLICATE_PUNCH) {
        OUT.Print(F(" card="));
        OUT.Print(callback.card_id);
    }
    OUT.Println();
#ifdef LOGGER
    logger.Print();
#endif

    if (res == ErrorCode::DUPLICATE_PUNCH)
        res = ErrorCode::OK;
    return res;
}

ErrorCode Puncher::DoReadOut()
{
    _buzzer.SignalDit();

    struct Callback : AOP::PunchCard::ICallback
    {
        OutMux &outMux;
        uint16_t card_id{};

        Callback(OutMux &outMux)
            : outMux{outMux}
        {
        }

        void OnCardId(uint16_t card_id) override
        {
            this->card_id = card_id;
        }

        void SetDebugInfo(std::string &dump) override
        {
            Stats *stats = reinterpret_cast<Stats *>(dump.data());
            stats->FromN();
            stats->Print(outMux);
        }
    } callback{_outMux};

    int maxCount = std::stoi(_settings.GetCardModeArg());

    MifareClassic mifareClassic;
    AOP::PunchCard punchCard{&mifareClassic, _settings.GetKey(), &callback};
    std::vector<AOP::PunchCard::CardReadOut> out;
    auto res = punchCard.ReadOut(maxCount, out);
    if (res != ErrorCode::OK) {
        return res;
    }
    _outMux.Print(F("card-readout="));
    _outMux.Println(out.size());
    for (const auto &readOut : out) {
        _outMux.Print(F("card="));
        _outMux.Println(readOut.cardId);
        _outMux.Print(F("punches="));
        _outMux.Println(readOut.punches.size());
        for (const auto &punch : readOut.punches) {
            _outMux.Print(punch.GetStation());
            _outMux.Print(' ');
            _outMux.Println(punch.GetTimestamp());
        }
    }
    _outMux.Println();
    return ErrorCode::OK;
}

ErrorCode Puncher::DoFormat()
{
    _buzzer.SignalDit();

    std::optional<uint16_t> cardId;
    const auto &arg = _settings.GetCardModeArg();
    if (!arg.empty() && std::isdigit(arg[0])) {
        cardId = std::atoi(arg.c_str());
        _outMux.Print(F("card-format "));
        _outMux.Print(cardId.value());
        _outMux.Print(' ');
    } else {
        _outMux.Print(F("card-clear "));
    }

    MifareClassic mifareClassic;
    AOP::PunchCard punchCard{&mifareClassic, _settings.GetKey()};
    auto res = punchCard.Format(cardId, _settings.GetKnownKeys());
    if (res != ErrorCode::OK) {
        _outMux.Print(F(" FAIL"));
        _outMux.Println(static_cast<int>(res));
        return res;
    } else {
        _outMux.Println(F(" OK"));
    }
    _outMux.Println();
    return ErrorCode::OK;
}
