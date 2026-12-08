#include "hal/mifare.hpp"
#include "pins.h"
#include <MFRC522v2.h>
#include <MFRC522DriverSPI.h>
#include <MFRC522DriverPinSimple.h>

namespace HAL {

MFRC522DriverPinSimple ss_pin = SPI_SS;
MFRC522DriverSPI driver{ss_pin}; // Create SPI driver.
MFRC522 mfrc522{driver};  // Create MFRC522 instance.

struct MifareClassic : AOP::IMifare
{
    uint8_t BlockToSector(uint8_t block) const override
    {
        return block / 4;
    }

    uint8_t AuthenticateSectorWithKeyA(uint8_t sector, const uint8_t *key) override
    {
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
    }

    uint8_t ReadBlock(uint8_t block, uint8_t *data, uint8_t &dataSize) override
    {
        auto status = mfrc522.MIFARE_Read(block, data, &dataSize);
        if (status) {
            Serial.print(F("Read failed: "));
            Serial.println(static_cast<int>(status));
        } else {
        }
        return status;
    }

    uint8_t WriteBlock(uint8_t block, const uint8_t *data, uint8_t dataSize) override
    {
        auto status = mfrc522.MIFARE_Write(block, const_cast<uint8_t *>(data), IMifare::BLOCK_SIZE);
        if (status) {
            Serial.print(F("Write failed: "));
            Serial.println(static_cast<int>(status));
        }
        return status;
    }
};

MifareClassic mifareClassic;

void Mifare::Setup()
{
#ifdef PROMICRO
    SPI.setPins(SPI_MISO, SPI_SCK, SPI_MOSI);
    SPI.begin();
#else
    SPI.begin(SPI_SCK, SPI_MISO, SPI_MOSI, SPI_SS);
#endif
    mfrc522.PCD_Init();  // Init MFRC522 board.
}

bool Mifare::SelfCheck()
{
    // Test MFRC522 connectivity
    byte version = driver.PCD_ReadRegister(MFRC522Constants::VersionReg);
    Serial.printf("MFRC522 version=0x%02x\n", (int)version);
    return version != 0x00 && version != 0xff;
}

AOP::IMifare* Mifare::Get()
{
    return &mifareClassic;
}

void Mifare::Reset()
{
    mfrc522.PCD_Reset();
    mfrc522.PCD_Init();
}

AOP::ErrorCode Mifare::DetectCard()
{
    // Reset the loop if no new card present on the sensor/reader. This saves the entire process when idle.
    if (!mfrc522.PICC_IsNewCardPresent()) {
        return AOP::ErrorCode::NO_CARD;
    }

    // Select one of the cards.
    if (!mfrc522.PICC_ReadCardSerial()) {
        return AOP::ErrorCode::NO_SERIAL;
    }

    if (MFRC522Constants::PICC_TYPE_MIFARE_1K != mfrc522.PICC_GetType(mfrc522.uid.sak)) {
        mfrc522.PICC_HaltA();
        return AOP::ErrorCode::WRONG_CARD;
    }

    return AOP::ErrorCode::OK;
}

void Mifare::StopCard()
{
    mfrc522.PICC_HaltA();
    mfrc522.PCD_StopCrypto1();
}

} //namespace HAL;
