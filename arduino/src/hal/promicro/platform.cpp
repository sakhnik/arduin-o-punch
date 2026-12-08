#include "hal/platform.hpp"
#include "pins.h"

#include <SPI.h>
#include <Wire.h>

namespace HAL {

void Platform::Setup()
{
}

void Platform::SetPowerNormal()
{
}

void Platform::SetPowerRadio()
{
}

void Platform::DeepSleep()
{
}

void Platform::LightSleep(int timeMs)
{
    delay(timeMs);
}

bool Platform::WasResetWakeup()
{
    return false;
}

//namespace {
//
//static RTC_DATA_ATTR uint32_t magic;
//static RTC_DATA_ATTR uint32_t bootCount;
//static RTC_DATA_ATTR uint32_t lastResetReason;
//
//struct RtcLog
//{
//public:
//    RtcLog()
//    {
//        isRTCReliable = magic == 0xCAFEBABE;
//        if (!isRTCReliable) {
//            bootCount = 0;
//            magic = 0xCAFEBABE;
//        }
//
//        ++bootCount;
//        lastResetReason = esp_reset_reason();
//    }
//
//    bool IsReliable() { return isRTCReliable; }
//
//private:
//    bool isRTCReliable = false;
//} RTC_LOG;
//
//} //namespace;

bool Platform::HasBootLog()
{
    return false;
}

Platform::BootLog Platform::GetBootLog()
{
    BootLog log;
    log.bootCount = 1;
//    log.bootCount = bootCount;
//
//    switch (static_cast<esp_reset_reason_t>(lastResetReason)) {
//    case ESP_RST_UNKNOWN: 	log.lastResetReason = "UNKNOWN";    break;
//    case ESP_RST_POWERON:   log.lastResetReason = "POWERON";    break;
//    case ESP_RST_EXT:       log.lastResetReason = "EXT";        break;
//    case ESP_RST_SW:        log.lastResetReason = "SW";         break;
//    case ESP_RST_PANIC:     log.lastResetReason = "PANIC";      break;
//    case ESP_RST_INT_WDT:   log.lastResetReason = "INT_WDT"; 	break;
//    case ESP_RST_TASK_WDT:  log.lastResetReason = "TASK_WDT"; 	break;
//    case ESP_RST_WDT:       log.lastResetReason = "WDT";        break;
//    case ESP_RST_DEEPSLEEP: log.lastResetReason = "DEEPSLEEP";  break;
//    case ESP_RST_BROWNOUT:  log.lastResetReason = "BROWNOUT";   break;
//    case ESP_RST_SDIO:      log.lastResetReason = "SDIO";       break;
//    }
    return log;
}

} //namespace HAL;
