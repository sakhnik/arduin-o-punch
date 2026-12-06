#include "Settings.hpp"
#include "Buzzer.hpp"
#include "hal/rtc.hpp"
#include "hal/time.hpp"
#include "aop/TZ.hpp"
#include <algorithm>
#include <cstddef>

Settings::Settings(Buzzer &buzzer)
    : _buzzer{&buzzer}
{
}

void Settings::Setup()
{

    _id = HAL::Prefs{}.GetId();
    if (_id == AOP::PunchCard::CLEAR_STATION) {
        _cardMode = CardMode::Format;
    }

    HAL::Prefs{}.GetKey(_key);
    HAL::Prefs{}.GetKnownKeys(_knownKeys);

    _active_minutes = HAL::Prefs{}.GetTActM();
    _active_ms = 60000ul * _active_minutes;
    _eco_minutes = HAL::Prefs{}.GetTEcoM();
    _eco_ms = 60000ul * _eco_minutes;
#if defined(ENABLE_WIFI) && ENABLE_WIFI
    _wifi_ssid = HAL::Prefs{}.GetWifiSsid();
    _wifi_pass = HAL::Prefs{}.GetWifiPass();
#endif
}

void Settings::SetupLate()
{
#ifndef __ZEPHYR__
    // Prepare to record the punches
    uint32_t now = GetClock(nullptr) / 1000;
    _recorder.Setup(now);
#endif
}

bool Settings::IsKeyDefault()
{
    HAL::LockGuard lock{_dataMx};
    for (size_t i = 0; i < KEY_SIZE; ++i) {
        if (_key[i] != 0xff)
            return false;
    }
    return true;
}

Settings::KeyT Settings::GetKey()
{
    HAL::LockGuard lock{_dataMx};
    return _key;
}

void Settings::SetKey(const KeyT &key)
{
    {
        HAL::LockGuard lock{_dataMx};
        if (_key == key)
            return;
        _key = key;
        HAL::Prefs{}.PutKey(_key);
    }

    NotifyWatchers();
}

const Settings::KeysT& Settings::GetKnownKeys()
{
    return _knownKeys;
}

void Settings::SetKnownKeys(KeysT &&keys)
{
    {
        HAL::LockGuard lock{_dataMx};
        if (_knownKeys == keys)
            return;
        _knownKeys = std::move(keys);
        HAL::Prefs{}.PutKnownKeys(_knownKeys);
    }

    NotifyWatchers();
}

AOP::DateTime Settings::GetDateTime() const
{
    return AOP::TZ::ToLocal(HAL::RTC::Now());
}

uint32_t Settings::GetClock(const AOP::DateTime *date_time) const
{
    if (!date_time) {
        auto dt = GetDateTime();
        return GetClock(&dt);
    }
    // TODO: subsecond resolution
    uint32_t clock = date_time->hour;
    clock = clock * 60 + date_time->minute;
    clock = clock * 60 + date_time->second;
    // We take milliseconds from arduino clock. This is only useful if we copare
    // close clock readings. Otherwise, the milliseconds should be ignored.
    return clock * 1000 + HAL::Millis() % 1000;
}

void Settings::SetClock(uint32_t clock)
{
    auto now = GetDateTime();
    //auto ms = clock % 1000;
    clock /= 1000;
    auto sec = clock % 60;
    clock /= 60;
    auto min = clock % 60;
    clock /= 60;
    AOP::DateTime adjusted(now.year, now.month, now.day, clock, min, sec);
    adjusted = AOP::TZ::ToStandard(adjusted);
    HAL::RTC::Adjust(adjusted);
}

void Settings::SetDateTime(uint32_t timestamp)
{
    auto adjusted = AOP::DateTime::FromUnix(timestamp);
    adjusted = AOP::TZ::ToStandard(adjusted);
    HAL::RTC::Adjust(adjusted);
}

uint8_t Settings::GetId()
{
    HAL::LockGuard lock{_dataMx};
    return _id;
}

void Settings::SetId(uint8_t id)
{
    {
        HAL::LockGuard lock{_dataMx};
        if (_id == id)
            return;
        _id = id;
        HAL::Prefs{}.PutId(_id);
    }

    NotifyWatchers();
}

uint32_t Settings::GetActiveMinutes()
{
    HAL::LockGuard lock{_dataMx};
    return _active_minutes;
}

uint32_t Settings::GetActiveMs()
{
    HAL::LockGuard lock{_dataMx};
    return _active_ms;
}

void Settings::SetActiveMinutes(uint32_t minutes)
{
    {
        HAL::LockGuard lock{_dataMx};
        if (_active_minutes == minutes)
            return;
        _active_minutes = minutes;
        _active_ms = 60000ul * _active_minutes;
        HAL::Prefs().PutTActM(_active_minutes);
    }

    NotifyWatchers();
}

uint32_t Settings::GetEcoMinutes()
{
    HAL::LockGuard lock{_dataMx};
    return _eco_minutes;
}

uint32_t Settings::GetEcoMs()
{
    HAL::LockGuard lock{_dataMx};
    return _eco_ms;
}

void Settings::SetEcoMinutes(uint32_t minutes)
{
    {
        HAL::LockGuard lock{_dataMx};
        if (_eco_minutes == minutes)
            return;
        _eco_minutes = minutes;
        _eco_ms = 60000ul * _eco_minutes;
        HAL::Prefs{}.PutTEcoM(_eco_minutes);
    }

    NotifyWatchers();
}

#if defined(ENABLE_WIFI) && ENABLE_WIFI
std::string Settings::GetWifiSsid()
{
    HAL::LockGuard lock{_dataMx};
    return _wifi_ssid;
}

void Settings::SetWifiSsid(std::string_view ssid)
{
    {
        HAL::LockGuard lock{_dataMx};
        if (_wifi_ssid == ssid)
            return;
        _wifi_ssid = ssid;
        HAL::Prefs{}.PutWifiSsid(_wifi_ssid);
    }

    NotifyWatchers();
}

std::string Settings::GetWifiPass()
{
    HAL::LockGuard lock{_dataMx};
    return _wifi_pass;
}

void Settings::SetWifiPass(std::string_view pass)
{
    {
        HAL::LockGuard lock{_dataMx};
        if (_wifi_pass == pass)
            return;
        _wifi_pass = pass;
        HAL::Prefs{}.PutWifiPass(_wifi_pass);
    }

    NotifyWatchers();
}
#endif

size_t Settings::Subscribe(OnChangeT on_change)
{
    HAL::LockGuard lock{_watchersMx};
    auto it = std::find_if(watchers.begin(), watchers.end(), [](OnChangeT w) { return !w; });
    if (it != watchers.end()) {
        *it = on_change;
    }
    return it - watchers.begin();
}

void Settings::Unsubscribe(size_t idx)
{
    HAL::LockGuard lock{_watchersMx};
    if (idx < watchers.size())
        watchers[idx] = {};
}

void Settings::NotifyWatchers()
{
    HAL::LockGuard lock{_watchersMx};
    for (const auto &w : watchers) {
        if (w) {
            w();
        }
    }
}

void Settings::ActivateCardReadOutMode(std::string_view arg)
{
    _cardMode = CardMode::ReadOut;
    while (!arg.empty() && !std::isdigit(arg.front())) {
        arg = arg.substr(1);
    }
    if (arg.empty())
        arg = "1";
    _cardModeArg = arg;
}

void Settings::ActivateCardFormatMode(std::string_view arg)
{
    _cardMode = CardMode::Format;
    while (!arg.empty() && !std::isdigit(arg.front())) {
        arg = arg.substr(1);
    }
    _cardModeArg = arg;
}
