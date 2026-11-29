#include "Puncher.hpp"
#include "Settings.hpp"
#include "aop/PunchCard.hpp"
#include "Buzzer.hpp"
#include "Operation.hpp"
#include "OutMux.hpp"
#include "hal/time.hpp"
#include "hal/mifare.hpp"

#include <endian.h>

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
            stats.ToN();
            return std::string(reinterpret_cast<const char *>(&stats), sizeof(Stats));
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

        void SetDebugInfo(std::string &dump) override
        {
            Stats *stats = reinterpret_cast<Stats *>(dump.data());
            stats->FromN();
            stats->Print(outMux);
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
