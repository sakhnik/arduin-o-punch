#include "hal/platform.hpp"
#include "pins.h"

#include <SPI.h>
#include <Wire.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <driver/gpio.h>

namespace HAL {

// Hold some pins in the high state during sleep to keep RFC522 and DS3231 switched off and to avoid parasitic current
static constexpr const int HIGH_PINS[] = {MOSFET_PIN, BUZZER_PIN};

void Platform::Setup()
{
    gpio_deep_sleep_hold_dis();
    for (int pin : HIGH_PINS) {
        gpio_hold_dis(static_cast<gpio_num_t>(pin));
    }

    pinMode(WAKEUP_PIN, INPUT_PULLUP);
}

void Platform::SetPowerNormal()
{
    // Set the CPU frequency to 10 MHz for power optimization
    setCpuFrequencyMhz(10);
}

void Platform::SetPowerRadio()
{
    setCpuFrequencyMhz(80);
}

void Platform::DeepSleep()
{
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
    esp_deep_sleep_enable_gpio_wakeup(1ULL << WAKEUP_PIN, ESP_GPIO_WAKEUP_GPIO_LOW);

    // stop buses
    SPI.end();
    Wire.end();

    // Configure high impedance state for the I²C and SPI
    auto high_z = [](int pin) {
        gpio_set_direction((gpio_num_t)pin, GPIO_MODE_DISABLE);
        gpio_set_pull_mode((gpio_num_t)pin, GPIO_FLOATING);
    };

    high_z(SPI_MOSI);
    high_z(SPI_MISO);
    high_z(SPI_SCK);
    high_z(SPI_SS);
    high_z(I2C_SDA);
    high_z(I2C_SCL);

    for (int pin : HIGH_PINS) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, HIGH);
        gpio_hold_en(static_cast<gpio_num_t>(pin));
    }

    // Enable the pins hold
    gpio_deep_sleep_hold_en();

    delay(100);
    esp_deep_sleep_start();
}

void Platform::LightSleep(int timeMs)
{
    esp_sleep_enable_timer_wakeup(timeMs * 1000ull);
    esp_light_sleep_start();
}

bool Platform::WasResetWakeup()
{
    return esp_reset_reason() == ESP_RST_DEEPSLEEP;
}

namespace {

static RTC_DATA_ATTR uint32_t magic;
static RTC_DATA_ATTR uint32_t bootCount;
static RTC_DATA_ATTR uint32_t lastResetReason;

struct RtcLog
{
public:
    RtcLog()
    {
        isRTCReliable = magic == 0xCAFEBABE;
        if (!isRTCReliable) {
            bootCount = 0;
            magic = 0xCAFEBABE;
        }

        ++bootCount;
        lastResetReason = esp_reset_reason();
    }

    bool IsReliable() { return isRTCReliable; }

private:
    bool isRTCReliable = false;
} RTC_LOG;

} //namespace;

const char *Platform::GetName()
{
    return "esp";
}

const char *Platform::GetModeCurrents()
{
    // Order: Active, Eco, BLE, WiFi, Sleep
    return "20,10,100,100,0.05";
}

int Platform::GetBatteryMillivolts()
{
    return -1;
}

bool Platform::HasBootLog()
{
    return RTC_LOG.IsReliable();
}

Platform::BootLog Platform::GetBootLog()
{
    BootLog log;
    log.bootCount = bootCount;

    switch (static_cast<esp_reset_reason_t>(lastResetReason)) {
    case ESP_RST_UNKNOWN: 	log.lastResetReason = "UNKNOWN";    break;
    case ESP_RST_POWERON:   log.lastResetReason = "POWERON";    break;
    case ESP_RST_EXT:       log.lastResetReason = "EXT";        break;
    case ESP_RST_SW:        log.lastResetReason = "SW";         break;
    case ESP_RST_PANIC:     log.lastResetReason = "PANIC";      break;
    case ESP_RST_INT_WDT:   log.lastResetReason = "INT_WDT"; 	break;
    case ESP_RST_TASK_WDT:  log.lastResetReason = "TASK_WDT"; 	break;
    case ESP_RST_WDT:       log.lastResetReason = "WDT";        break;
    case ESP_RST_DEEPSLEEP: log.lastResetReason = "DEEPSLEEP";  break;
    case ESP_RST_BROWNOUT:  log.lastResetReason = "BROWNOUT";   break;
    case ESP_RST_SDIO:      log.lastResetReason = "SDIO";       break;
    }
    return log;
}

} //namespace HAL;
