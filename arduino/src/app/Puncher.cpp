#include "Puncher.hpp"
#include "Settings.hpp"
#include "aop/PunchCard.hpp"
#include "Buzzer.hpp"
#include "Operation.hpp"
#include "OutMux.hpp"
#include "hal/time.hpp"
#include "hal/mifare.hpp"
#include <iterator>
#include <string>

namespace {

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
    HAL::Mifare::Setup();

    bool signalled = false;
    while (!HAL::Mifare::SelfCheck()) {
        if (!signalled) {
            signalled = true;
            _buzzer.SignalMFRCFail();
        }
        HAL::Delay(1000);
    }

    return 0;
}

AOP::ErrorCode Puncher::Punch()
{
    // Soft reset the RFID chip periodically when the buzzer is silent to avoid distraction
    static int loopCount = 0;
    if (++loopCount > 100 && _buzzer.IsIdle()) {
        loopCount = 0;
        HAL::Mifare::Reset();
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
        return AOP::ErrorCode::NO_CARD;
    }

    if (auto res = HAL::Mifare::DetectCard()) {
        return res;
    }

    AOP::ErrorCode res = AOP::ErrorCode::OK;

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

    HAL::Mifare::StopCard();

    if (res == AOP::ErrorCode::OK) {
        lastPunchTimeMs = now;
    }

    return res;
}

AOP::ErrorCode Puncher::DoPunch()
{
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

            std::string buf;
            // size
            buf.push_back(0);
            buf.push_back(0);
            // version
            buf.push_back(1);
            // time stats
            for (int i = 0; i < static_cast<int>(OperationMode::Count); ++i) {
                buf.push_back(stats.timeStats[i] & 0xff);
                buf.push_back((stats.timeStats[i] >> 8) & 0xff);
                buf.push_back((stats.timeStats[i] >> 16) & 0xff);
                buf.push_back((stats.timeStats[i] >> 24) & 0xff);
            }
            // currents (mA) per mode, CSV
            buf.push_back(stats.currents.size() & 0xff);
            buf.append(stats.currents);
            // platform id
            buf.push_back(stats.platform.size() & 0xff);
            buf.append(stats.platform);
            // boot log
            buf.push_back(stats.bootCount & 0xff);
            buf.push_back((stats.bootCount >> 8) & 0xff);
            buf.push_back(stats.lastResetReason.size() & 0xff);
            for (char ch : stats.lastResetReason) {
                buf.push_back(ch);
            }
            // battery voltage (mV), 0xffff if unknown
            uint16_t mv = stats.batteryMv < 0 ? 0xffff : static_cast<uint16_t>(stats.batteryMv);
            buf.push_back(mv & 0xff);
            buf.push_back((mv >> 8) & 0xff);

            // Fill in the actual size
            buf[0] = buf.size() & 0xff;
            buf[1] = (buf.size() >> 8) & 0xff;

            return buf;
        }

        void ConfirmDebugInfo(size_t) override
        {
        }
    } callback{_operation};

    auto *mifare = HAL::Mifare::Get();
    AOP::PunchCard punchCard{mifare, _settings.GetKey(), &callback};
    uint32_t timestamp = _settings.GetClock(nullptr) / 1000;
    AOP::Punch punch{_settings.GetId(), timestamp};
    auto res = punchCard.Punch(punch);
    if (res == AOP::ErrorCode::OK) {
        // If the punch was successful, record the card id.
        _settings.GetRecorder().Record(callback.card_id, timestamp);
    }
    // The station could be configured to clear a card
    //auto res = punchCard.Clear();
    OUT.Print(F("Punch: "));
    OUT.Print(res.ToStr());
    if (res == AOP::ErrorCode::OK || res == AOP::ErrorCode::DUPLICATE_PUNCH) {
        OUT.Print(F(" card="));
        OUT.Print(callback.card_id);
    }
    OUT.Println();

    if (res == AOP::ErrorCode::DUPLICATE_PUNCH)
        res = AOP::ErrorCode::OK;
    return res;
}

AOP::ErrorCode Puncher::DoReadOut()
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

        void SetDebugInfo(const std::string &dump) override
        {
            constexpr const size_t COUNT = static_cast<size_t>(OperationMode::Count);
            constexpr const size_t SIZE_OFFSET = 0;
            constexpr const size_t VERSION_OFFSET = SIZE_OFFSET + 2;
            if (dump.size() < VERSION_OFFSET + 1)
                return;
            const uint8_t *d = reinterpret_cast<const uint8_t *>(dump.data());

            Stats stats;
            uint16_t size = d[SIZE_OFFSET] | ((uint16_t)d[SIZE_OFFSET + 1] << 8);
            if (size != dump.size())
                return;
            stats.version = d[VERSION_OFFSET];

            auto readTimes = [&](size_t offset) {
                for (size_t i = 0; i < COUNT; ++i) {
                    auto off = offset + 4 * i;
                    stats.timeStats[i] = d[off];
                    stats.timeStats[i] |= (uint32_t)d[off + 1] << 8;
                    stats.timeStats[i] |= (uint32_t)d[off + 2] << 16;
                    stats.timeStats[i] |= (uint32_t)d[off + 3] << 24;
                }
            };

            if (stats.version == 0) {
                // Original fixed layout (ESP32 stations):
                // size(2) version(1) bootCount(2) resetReason(1, esp_reset_reason_t) timeStats(4 * COUNT)
                constexpr const size_t BOOT_OFFSET = VERSION_OFFSET + 1;
                constexpr const size_t REASON_OFFSET = BOOT_OFFSET + 2;
                constexpr const size_t TIME_OFFSET = REASON_OFFSET + 1;
                if (dump.size() < TIME_OFFSET + 4 * COUNT)
                    return;
                stats.bootCount = d[BOOT_OFFSET] | ((uint16_t)d[BOOT_OFFSET + 1] << 8);
                static const char *const REASONS[] = {
                    "UNKNOWN", "POWERON", "EXT", "SW", "PANIC", "INT_WDT", "TASK_WDT",
                    "WDT", "DEEPSLEEP", "BROWNOUT", "SDIO",
                };
                uint8_t reason = d[REASON_OFFSET];
                stats.lastResetReason = reason < std::size(REASONS)
                    ? REASONS[reason] : "UNKNOWN(" + std::to_string(reason) + ")";
                readTimes(TIME_OFFSET);
                stats.currents = "20,10,100,100,0.05";
                stats.platform = "esp";
            } else {
                // Version 1: size(2) version(1) timeStats(4 * COUNT) currents(1 len + CSV)
                //            platform(1 len + string) bootCount(2) resetReason(1 len + string)
                //            [batteryMv(2, 0xffff = unknown)], optional trailing field
                constexpr const size_t TIME_OFFSET = VERSION_OFFSET + 1;
                constexpr const size_t CURRENT_OFFSET = TIME_OFFSET + 4 * COUNT;
                if (dump.size() < CURRENT_OFFSET + 1)
                    return;
                size_t len = d[CURRENT_OFFSET];
                const size_t PLATFORM_OFFSET = CURRENT_OFFSET + 1 + len;
                if (dump.size() < PLATFORM_OFFSET + 1)
                    return;
                size_t platformLen = d[PLATFORM_OFFSET];
                const size_t BOOT_OFFSET = PLATFORM_OFFSET + 1 + platformLen;
                const size_t REASON_OFFSET = BOOT_OFFSET + 2;
                if (dump.size() < REASON_OFFSET + 1 || dump.size() < REASON_OFFSET + 1 + d[REASON_OFFSET])
                    return;
                readTimes(TIME_OFFSET);
                stats.currents.assign(dump, CURRENT_OFFSET + 1, len);
                stats.platform.assign(dump, PLATFORM_OFFSET + 1, platformLen);
                stats.bootCount = d[BOOT_OFFSET] | ((uint16_t)d[BOOT_OFFSET + 1] << 8);
                stats.lastResetReason.assign(dump, REASON_OFFSET + 1, d[REASON_OFFSET]);
                const size_t BATTERY_OFFSET = REASON_OFFSET + 1 + d[REASON_OFFSET];
                if (dump.size() >= BATTERY_OFFSET + 2) {
                    uint16_t mv = d[BATTERY_OFFSET] | ((uint16_t)d[BATTERY_OFFSET + 1] << 8);
                    stats.batteryMv = mv == 0xffff ? -1 : mv;
                }
            }

            stats.Print(outMux);
        }
    } callback{_outMux};

    int maxCount = std::stoi(_settings.GetCardModeArg());

    auto *mifare = HAL::Mifare::Get();
    AOP::PunchCard punchCard{mifare, _settings.GetKey(), &callback};
    std::vector<AOP::PunchCard::CardReadOut> out;
    auto res = punchCard.ReadOut(maxCount, out);
    if (res != AOP::ErrorCode::OK) {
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
    return AOP::ErrorCode::OK;
}

AOP::ErrorCode Puncher::DoFormat()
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

    auto *mifare = HAL::Mifare::Get();
    AOP::PunchCard punchCard{mifare, _settings.GetKey()};
    auto res = punchCard.Format(cardId, _settings.GetKnownKeys());
    if (res != AOP::ErrorCode::OK) {
        _outMux.Print(F(" FAIL"));
        _outMux.Println(static_cast<int>(res));
        return res;
    } else {
        _outMux.Println(F(" OK"));
    }
    _outMux.Println();
    return AOP::ErrorCode::OK;
}
