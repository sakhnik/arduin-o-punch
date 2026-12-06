#pragma once

#ifndef __ZEPHYR__
#include "aop/Recorder.hpp"
#endif
#include "aop/PunchCard.hpp"
#include "aop/DateTime.hpp"
#include "hal/mutex.hpp"
#include "hal/prefs.hpp"

#include <array>
#include <functional>
#include <string_view>

class Buzzer;

class Settings
{
public:
    Settings(Buzzer &buzzer);

    Buzzer& GetBuzzer() const { return *_buzzer; }

    void Setup();
    void SetupLate();

    static constexpr const size_t KEY_SIZE = 6;
    using KeyT = AOP::IMifare::KeyT;
    KeyT GetKey();
    void SetKey(const KeyT &key);
    bool IsKeyDefault();

    using KeysT = AOP::PunchCard::KeysT;
    const KeysT& GetKnownKeys();
    void SetKnownKeys(KeysT &&);

    AOP::DateTime GetDateTime() const;
    uint32_t GetClock(const AOP::DateTime *date_time) const;
    void SetClock(uint32_t clock);
    void SetDateTime(uint32_t timestamp);

    uint8_t GetId();
    void SetId(uint8_t id);

    // Active polling time before going to the light sleep eco mode
    uint32_t GetActiveMinutes();
    void SetActiveMinutes(uint32_t minutes);
    uint32_t GetActiveMs();

    // Polling with light sleep before going to the deep sleep
    uint32_t GetEcoMinutes();
    void SetEcoMinutes(uint32_t minutes);
    uint32_t GetEcoMs();

#ifndef __ZEPHYR__
    AOP::Recorder& GetRecorder() { return _recorder; }
#endif

#if defined(ENABLE_WIFI) && ENABLE_WIFI
    std::string GetWifiSsid();
    void SetWifiSsid(std::string_view ssid);

    std::string GetWifiPass();
    void SetWifiPass(std::string_view pass);
#endif

    using OnChangeT = std::function<void(void)>;
    size_t Subscribe(OnChangeT);
    void Unsubscribe(size_t);

    enum class CardMode
    {
        Punch,
        ReadOut,
        Format,
    };

    CardMode GetActiveCardMode() { return _cardMode; }
    const std::string& GetCardModeArg() const { return _cardModeArg; }

    void ActivateCardPunchMode() { _cardMode = CardMode::Punch; }
    void ActivateCardReadOutMode(std::string_view arg);
    void ActivateCardFormatMode(std::string_view arg);

private:
    Buzzer *_buzzer;
    HAL::Mutex _watchersMx;
    std::array<OnChangeT, 4> watchers = {};

    HAL::Mutex _dataMx;
    uint8_t _id = HAL::Prefs::ID_DEFAULT;
    KeyT _key = HAL::Prefs::KEY_DEFAULT;
    KeysT _knownKeys;

    uint16_t _active_minutes = HAL::Prefs::T_ACT_M_DEFAULT;
    uint32_t _active_ms = 60000ul * _active_minutes;
    uint16_t _eco_minutes = HAL::Prefs::T_ECO_M_DEFAULT;
    uint32_t _eco_ms = 60000ul * _eco_minutes;

#if defined(ENABLE_WIFI) && ENABLE_WIFI
    std::string _wifi_ssid;
    std::string _wifi_pass;
#endif

#ifndef __ZEPHYR__
    AOP::Recorder _recorder;
#endif

    CardMode _cardMode = CardMode::Punch;
    std::string _cardModeArg;

    void NotifyWatchers();

    friend struct RecorderAccess;
};
