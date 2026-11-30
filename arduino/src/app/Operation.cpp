#include "Operation.hpp"
#include "Buzzer.hpp"
#include "Printer.hpp"
#include "Settings.hpp"
#include "Bluetooth.hpp"
#include "Network.hpp"
#include "ActivityCounter.hpp"
#include "RtcLog.hpp"
#include "hal/rtc.hpp"
#include "hal/time.hpp"
#include "hal/platform.hpp"
#ifdef ESP32
#include <Preferences.h>
#endif

namespace {

#ifdef ESP32
Preferences prefs;
#endif

constexpr const int TIME_TO_SLEEP_MS = 500;

constexpr const char *const PREF_STATS = "stats";
constexpr const char *const PREF_PREV_TRANSITION = "prev-trans";
constexpr const char *const PREF_PREV_MODE = "prev-mode";
constexpr const char *const PREF_TIMES = "times";

} //namespace;

Operation::Operation(Buzzer &buzzer, Settings &settings, OutMux &outMux, Bluetooth &bluetooth, Network &network)
    : buzzer{buzzer}
    , settings{settings}
    , bluetooth{bluetooth}
    , network{network}
    , puncher{settings, *this, buzzer, outMux}
{
}

int Operation::Setup()
{
    HAL::Platform::Setup();

    if (!HAL::RTC::Setup()) {
        OUT.Println("Couldn't find RTC");
        buzzer.SignalRTCFail();
        return -1;
    }

    if (puncher.Setup())
        return -1;

#ifdef ESP32
    if (RtcLog::IsReliable()) {
        // Restore the previous mode to preserve the accurate statistics
        prefs.begin(PREF_STATS, true);
        prevTransitionTime = prefs.getULong(PREF_PREV_TRANSITION, HAL::RTC::Now().ToUnix());
        auto prevMode = prefs.getInt(PREF_PREV_MODE, static_cast<int>(Mode::Sleep));
        if (prevMode < static_cast<int>(Mode::Count)) {
            mode = static_cast<Mode>(prevMode);
        }
        prefs.getBytes(PREF_TIMES, timeStats.data(), sizeof(timeStats));
        prefs.end();
    } else {
#endif
        prevTransitionTime = HAL::RTC::Now().ToUnix();
#ifdef ESP32
    }
#endif

    prevCardTimeMs = HAL::Millis();
    return 0;
}

void Operation::SetupLate()
{
    if (!settings.IsKeyDefault()) {
        HAL::Platform::SetPowerNormal();

        // Transition to the default mode and record the time in the sleep/previous mode
        TransitionTo(Mode::Eco, /*silent=*/true);
    } else {
        TransitionTo(Mode::Active, /*silent=*/true);
    }

    // Stay up for at least some time
    EnsureSmallAwake(true);
}

void Operation::EnsureSmallAwake(bool force)
{
    constexpr uint32_t SMALL_AWAKE_MS = 10'000;

    auto now = HAL::Millis();
    if (force || now - prevCardTimeMs < SMALL_AWAKE_MS) {
        prevCardTimeMs = HAL::Millis() + SMALL_AWAKE_MS - settings.GetEcoMs();
    }
}

void Operation::Loop()
{
    for (int i = 0; i < 2; ++i) {
        auto res = puncher.Punch();
        if (!res) {
            TransitionToActive();
            buzzer.ConfirmPunch();
        } /*else {
            if (res == ErrorCode::NO_CARD) {
                Serial.print('.');
            } else {
                Serial.println((int)res);
            }
            Serial.flush();
        }*/

        if (res == AOP::ErrorCode::CARD_IS_FULL) {
            TransitionToActive();
            buzzer.SignalCardFull();
        } else if (res == AOP::ErrorCode::SERVICE_CARD) {
            TransitionToNext();
            EnsureSmallAwake();
        } else if (res == AOP::ErrorCode::DEBUG_CARD) {
            buzzer.ConfirmDebug();
        }
    }

    if (CheckSnooze()) {
        puncher.Setup();
    }
}

Operation::Mode Operation::GetNextMode()
{
    switch (mode) {
    case Mode::Active:
    case Mode::Eco:
        return Mode::BLE;
    case Mode::BLE:
#if defined(ENABLE_WIFI) && ENABLE_WIFI
        return Mode::WiFi;
    case Mode::WiFi:
#endif
        return Mode::Eco;
    default:
        break;
    }
    return Mode::Eco;
}

void Operation::TransitionTo(Mode nextMode, bool silent)
{
    switch (mode) {
    case Mode::Active:
    case Mode::Eco:
        break;
    case Mode::BLE:
        bluetooth.SwitchOff();
        break;
#if defined(ENABLE_WIFI) && ENABLE_WIFI
    case Mode::WiFi:
        network.SwitchOff();
        break;
#endif
    default:
        break;
    }

    // Record the time spent in the previous mode
    auto now = HAL::RTC::Now().ToUnix();
    {
        HAL::LockGuard lock{mutex};
        timeStats[static_cast<size_t>(mode)] += now - prevTransitionTime;
        prevTransitionTime = now;
#ifdef ESP32
        prefs.begin(PREF_STATS, false);
        prefs.putULong(PREF_PREV_TRANSITION, now);
        prefs.putInt(PREF_PREV_MODE, static_cast<int>(nextMode));
        prefs.end();
#endif
    }

    mode = nextMode;

    switch (mode) {
    case Mode::Active:
    case Mode::Eco:
        HAL::Platform::SetPowerNormal();
        if (!silent) {
            buzzer.SignalOk();
        }
        break;
    case Mode::BLE:
        HAL::Platform::SetPowerRadio();
        if (!silent) {
            buzzer.SignalBluetooth();
        }
        bluetooth.SwitchOn();
        break;
#if defined(ENABLE_WIFI) && ENABLE_WIFI
    case Mode::WiFi:
        HAL::Platform::SetPowerRadio();
        // It takes a second or so to initialize WiFi. The CPU will be busy.
        // Play a confirmation melody only after that to avoid distortion.
        network.SwitchOn();
        if (!silent) {
            buzzer.SignalWifi();
        }
        break;
#endif
    case Mode::Sleep:
        EnterSleep();
        break;
    default:
        // Shouldn't be reached
        break;
    }
}

void Operation::EnterSleep()
{
#ifdef ESP32
    prefs.begin(PREF_STATS, false);
    prefs.putULong(PREF_PREV_TRANSITION, prevTransitionTime);
    prefs.putBytes(PREF_TIMES, timeStats.data(), sizeof(timeStats));
    prefs.end();
#endif

    HAL::Platform::DeepSleep();

    // Should never reach!
    prevCardTimeMs = HAL::Millis();
}

void Operation::TransitionToActive()
{
    if (mode == Mode::Eco) {
        TransitionTo(Mode::Active, /*silent=*/true);
    }
    prevCardTimeMs = HAL::Millis();
}

void Operation::TransitionToNext()
{
    TransitionTo(GetNextMode());
}

bool Operation::CheckSnooze()
{
    if (settings.IsKeyDefault()) {
        return false;
    }

    auto millisNow = HAL::Millis();

    if (mode == Mode::BLE && bluetooth.GetInactivitySeconds() > 120) {
        TransitionTo(Mode::Eco);
        prevCardTimeMs = millisNow;
        return false;
    }

#if defined(ENABLE_WIFI) && ENABLE_WIFI
    if (mode == Mode::WiFi && network.GetInactivitySeconds() > 120) {
        TransitionTo(Mode::Eco);
        prevCardTimeMs = millisNow;
        return false;
    }
#endif

    if (mode == Mode::Eco && millisNow - prevCardTimeMs >= settings.GetEcoMs()) {
        TransitionTo(Mode::Sleep);
        // Never reached
        return false;
    }

    if (mode == Mode::Active && millisNow - prevCardTimeMs >= settings.GetActiveMs()) {
        TransitionTo(Mode::Eco, /*silent=*/true);
        prevCardTimeMs = millisNow;
        return false;
    }

    if (mode == Mode::Eco && !ActivityCounter::Instance().IsBusy()) {
        HAL::Platform::LightSleep(TIME_TO_SLEEP_MS);
        HAL::Delay(50);
        // Did snooze, need to reset the puncher
        return true;
    }

    return false;
}

void Operation::ResetStats()
{
    HAL::LockGuard lock{mutex};
    prevTransitionTime = HAL::RTC::Now().ToUnix();
    timeStats.fill(0);
}

Stats Operation::GetStats()
{
    Stats stats;
#ifdef ESP32
    stats.bootCount = RtcLog::bootCount;
    stats.lastResetReason = RtcLog::lastReset;
#endif

    auto now = HAL::RTC::Now().ToUnix();
    {
        HAL::LockGuard lock{mutex};
        for (int i = 0; i < static_cast<int>(OperationMode::Count); ++i) {
            stats.timeStats[i] = timeStats[i];
        }
        // Account the ongoing mode
        stats.timeStats[static_cast<size_t>(mode)] += now - prevTransitionTime;
        for (int i = 0; i < static_cast<int>(OperationMode::Count); ++i) {
            stats.timeStats[i] = timeStats[i];
        }
    }

    return stats;
}
