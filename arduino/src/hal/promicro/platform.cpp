#include "hal/platform.hpp"
#include "pins.h"

#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <nrf_soc.h>
#include <nrf_sdm.h>
#include <nrf_gpio.h>

namespace HAL {

// Pins driven LOW during sleep (MOSFET gate, buzzer, LED) so nothing leaks current.
// On nRF52 the output latch is retained in System OFF, so no hold API is needed.
static constexpr const int LOW_PINS[] = {MOSFET_PIN, BUZZER_PIN, LED_PIN};

namespace {

// Pin number -> physical nRF GPIO (P0.x / P1.x)
inline uint32_t Phys(int pin) { return g_ADigitalPinMap[pin]; }

// Use SoftDevice API when it is running, raw registers otherwise
inline bool SdEnabled()
{
    uint8_t en = 0;
    sd_softdevice_is_enabled(&en);
    return en;
}

// GPREGRET2 is only used across a deliberate deep sleep (System OFF):
//   bit7 = "going to deep sleep", bits5..0 = boot count.
// It is cleared on every boot and is zero while the app runs, because the bootloader
// may interpret other values in this register (a stale value kept the OTA bootloader
// in DFU mode after a successful update).
constexpr uint8_t FLAG_SLEEP = 0x80;
constexpr uint8_t COUNT_MASK = 0x3F;

inline uint8_t GpregGet() { return NRF_POWER->GPREGRET2; }

inline void GpregSet(uint8_t v)
{
    if (SdEnabled()) {
        sd_power_gpregret_clr(1, 0xFF);
        sd_power_gpregret_set(1, v);
    } else {
        NRF_POWER->GPREGRET2 = v;
    }
}

// Captured in a static constructor, before main() and before anything touches the registers
struct BootInfo
{
    BootInfo()
    {
        resetReas = NRF_POWER->RESETREAS;
        uint8_t g = GpregGet();

        wokeFromSleep = (g & FLAG_SLEEP) != 0;
        reliable = wokeFromSleep;   // the count is only known across a deep sleep

        uint8_t count = wokeFromSleep ? (g & COUNT_MASK) : 0;
        bootCount = count + 1;

        NRF_POWER->GPREGRET2 = 0;   // SoftDevice is not enabled yet
    }

    uint32_t resetReas;
    uint32_t bootCount;
    bool reliable;
    bool wokeFromSleep;
} BOOT;

} // namespace

void Platform::Setup()
{
    // After a System OFF wake the chip has reset, so pins are in their default state.
    // Drive them LOW right away so the MOSFET, buzzer and LED stay off while the app starts.
    for (int pin : LOW_PINS) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, LOW);
    }

    pinMode(WAKEUP_PIN, INPUT_PULLUP);
}

void Platform::SetPowerNormal() { /* nRF52840 has no CPU frequency scaling */ }
void Platform::SetPowerRadio()  { /* ditto */ }

void Platform::DeepSleep()
{
    // SENSE is level-based: if the pin is already LOW we would wake immediately.
    // Wait until the switch is released (HIGH) first.
    pinMode(WAKEUP_PIN, INPUT_PULLUP);
    while (digitalRead(WAKEUP_PIN) == LOW) {
        delay(10);
    }

    // Stop buses
    SPI.end();
    Wire.end();

    // Disconnect SPI/I2C pins completely (input buffer off, no pull)
    for (int pin : {SPI_MOSI, SPI_MISO, SPI_SCK, SPI_SS, I2C_SDA, I2C_SCL}) {
        nrf_gpio_cfg_default(Phys(pin));
    }

    // Drive and keep the "off" pins LOW
    for (int pin : LOW_PINS) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, LOW);
    }

    // Wake on LOW (internal pull-up + sense LOW)
    pinMode(WAKEUP_PIN, INPUT_PULLUP_SENSE);

    // Remember that this was a deliberate deep sleep
    GpregSet(FLAG_SLEEP | (BOOT.bootCount & COUNT_MASK));

    delay(100);

    if (SdEnabled()) {
        sd_power_system_off();
    } else {
        NRF_POWER->SYSTEMOFF = 1;
        __DSB();
        while (true) { __WFE(); }
    }
}

void Platform::LightSleep(int timeMs)
{
    // FreeRTOS tickless idle: CPU sleeps (WFE) between RTC ticks, RAM and state preserved
    delay(timeMs);
}

bool Platform::WasResetWakeup()
{
    return BOOT.wokeFromSleep;
}

const char *Platform::GetName()
{
    return "nrf";
}

const char *Platform::GetModeCurrents()
{
    // Order: Active, Eco, BLE, WiFi, Sleep
    return "20,10,20,0,0.002";
}

int Platform::GetBatteryMillivolts()
{
    // Sample VDDH/5 with the SAADC (internal 0.6V reference, gain 1/4 => 2.4V full scale, 12 bit).
    // nice!nano keeps the battery on VDDH, so VDDH is the battery voltage.
    // The SoftDevice doesn't use the SAADC, so it is safe to drive it directly.
    volatile int16_t raw = 0;
    NRF_SAADC->ENABLE = SAADC_ENABLE_ENABLE_Enabled;
    NRF_SAADC->RESOLUTION = SAADC_RESOLUTION_VAL_12bit;
    NRF_SAADC->CH[0].CONFIG =
        (SAADC_CH_CONFIG_GAIN_Gain1_4 << SAADC_CH_CONFIG_GAIN_Pos) |
        (SAADC_CH_CONFIG_MODE_SE << SAADC_CH_CONFIG_MODE_Pos) |
        (SAADC_CH_CONFIG_REFSEL_Internal << SAADC_CH_CONFIG_REFSEL_Pos);
    NRF_SAADC->CH[0].PSELP = SAADC_CH_PSELP_PSELP_VDDHDIV5;
    NRF_SAADC->CH[0].PSELN = SAADC_CH_PSELN_PSELN_NC;

    NRF_SAADC->RESULT.PTR = reinterpret_cast<uint32_t>(&raw);
    NRF_SAADC->RESULT.MAXCNT = 1;
    NRF_SAADC->EVENTS_STARTED = 0;
    NRF_SAADC->EVENTS_END = 0;
    NRF_SAADC->EVENTS_STOPPED = 0;

    // Bounded waits so a misbehaving peripheral can't hang the station
    auto wait = [](volatile uint32_t &ev) {
        for (uint32_t i = 0; i < 1000000 && !ev; ++i) {}
        bool ok = ev;
        ev = 0;
        return ok;
    };

    int result = -1;
    NRF_SAADC->TASKS_START = 1;
    if (wait(NRF_SAADC->EVENTS_STARTED)) {
        NRF_SAADC->TASKS_SAMPLE = 1;
        if (wait(NRF_SAADC->EVENTS_END)) {
            int32_t v = raw < 0 ? 0 : raw;
            // mV = raw * 2400 / 4095 * 5
            result = static_cast<int>(v * 2400L * 5 / 4095);
        }
    }
    NRF_SAADC->TASKS_STOP = 1;
    wait(NRF_SAADC->EVENTS_STOPPED);
    NRF_SAADC->ENABLE = SAADC_ENABLE_ENABLE_Disabled;
    return result;
}

bool Platform::HasBootLog()
{
    return BOOT.reliable;
}

Platform::BootLog Platform::GetBootLog()
{
    BootLog log;
    log.bootCount = BOOT.bootCount;

    uint32_t r = BOOT.resetReas;
    if (BOOT.wokeFromSleep || (r & (1UL << 16))) log.lastResetReason = "DEEPSLEEP"; // OFF: GPIO sense wake
    else if (r & (1UL << 0))  log.lastResetReason = "EXT";      // reset pin
    else if (r & (1UL << 1))  log.lastResetReason = "WDT";
    else if (r & (1UL << 2))  log.lastResetReason = "SW";
    else if (r & (1UL << 3))  log.lastResetReason = "LOCKUP";
    else if (r == 0)          log.lastResetReason = "POWERON";
    else                      log.lastResetReason = "UNKNOWN";
    return log;
}

} // namespace HAL
