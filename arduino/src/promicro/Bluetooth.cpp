#include "Bluetooth.hpp"
#include "../app/Bluetooth.hpp"
#include "../app/Settings.hpp"
#include "../app/Shell.hpp"
#include "aop/Utils.hpp"

#include <Arduino.h>
#include <bluefruit.h>
#include <cassert>

namespace Nrf52 {
namespace {

constexpr uint16_t MAX_PAYLOAD = 247 - 3;

// Bluefruit objects must live forever: services can't be unregistered.
BLEDfu bleDfu;
BLEDis bleDis;
BLEService shellSvc;
BLECharacteristic stdinChr;
BLECharacteristic stdoutChr;

char localName[16] = "AOP ";

// Bluefruit takes plain function pointers, so route through these
Shell *shellPtr = nullptr;
std::atomic<unsigned long> *lastStdinPtr = nullptr;
std::atomic<bool> active{false};

void OnStdin(uint16_t, BLECharacteristic *, uint8_t *data, uint16_t len)
{
    if (!active.load() || !len) {
        return;
    }
    shellPtr->ProcessInput(data, len);
    lastStdinPtr->store(millis());
}

} // namespace

Bluetooth::Bluetooth(OutMux &outMux, Settings &settings, Shell &shell)
    : _outMux{outMux}
    , _settings{settings}
    , _shell{shell}
{
}

void Bluetooth::Setup()
{
    _lastStdinTimeMs.store(millis());
    _txSignal = xSemaphoreCreateBinary();
}

void Bluetooth::SwitchOn()
{
    assert(!_taskHandle);

    _stopRequested.store(false);
    _lastStdinTimeMs.store(millis());

    _Start();
}

void Bluetooth::SwitchOff()
{
    assert(_taskHandle);

    _stopRequested.store(true);
    xSemaphoreGive(_txSignal);

    // wait for task to exit
    while (_taskHandle) {
        vTaskDelay(1);
    }

    _Stop();
}

void Bluetooth::_TaskEntry(void *arg)
{
    static_cast<Bluetooth *>(arg)->_Task();
}

void Bluetooth::_Task()
{
    while (!_stopRequested.load()) {

        // Wait until there is something to send
        if (!xSemaphoreTake(_txSignal, pdMS_TO_TICKS(500))) {
            continue;
        }

        while (!_stopRequested.load()) {

            // The MTU is negotiated after connecting, so query it every time
            size_t chunkSize = 20;
            uint16_t handle = Bluefruit.connHandle();
            BLEConnection *conn = Bluefruit.Connection(handle);
            if (conn && conn->connected() && conn->getMtu() > 23) {
                chunkSize = conn->getMtu() - 3;
            }

            auto chunk = (HAL::LockGuard{_txMutex}, _outBuffer.Get(chunkSize));
            if (!chunk.size) {
                break;
            }

            // Does nothing useful unless connected and subscribed.
            // Blocks while the SoftDevice TX queue is full.
            if (conn && conn->connected()) {
                stdoutChr.notify(handle, chunk.data, chunk.size);
            }

            // pacing
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }

    _taskHandle = nullptr;
    vTaskDelete(nullptr);
}

void Bluetooth::_InitOnce()
{
    if (_initialized) {
        return;
    }

    shellPtr = &_shell;
    lastStdinPtr = &_lastStdinTimeMs;

    Bluefruit.configPrphBandwidth(BANDWIDTH_MAX);  // MTU 247
    Bluefruit.begin(1, 0);
    Bluefruit.autoConnLed(false);
    Bluefruit.setTxPower(6);

    // OTA: should be the first service
    bleDfu.begin();

    bleDis.setManufacturer("sakhnik");
    bleDis.setModel("AOP");
    bleDis.setHardwareRev("v0.5");
    bleDis.setFirmwareRev(PROJECT_VERSION "-" GIT_REVISION);
    bleDis.begin();

    shellSvc.setUuid(BLEUuid{::Bluetooth::SHELL_SERVICE_UUID});
    shellSvc.begin();

    // Characteristics attach to the most recently begun service
    stdinChr.setUuid(BLEUuid{::Bluetooth::SHELL_STDIN_UUID});
    stdinChr.setProperties(CHR_PROPS_WRITE);
    stdinChr.setPermission(SECMODE_NO_ACCESS, SECMODE_OPEN);
    stdinChr.setMaxLen(MAX_PAYLOAD);  // default is only 20
    stdinChr.setUserDescriptor("stdin");
    stdinChr.setWriteCallback(OnStdin);
    stdinChr.begin();

    stdoutChr.setUuid(BLEUuid{::Bluetooth::SHELL_STDOUT_UUID});
    stdoutChr.setProperties(CHR_PROPS_NOTIFY);
    stdoutChr.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
    stdoutChr.setMaxLen(MAX_PAYLOAD);  // notify() truncates to this
    stdoutChr.setUserDescriptor("stdout");
    stdoutChr.begin();

    _initialized = true;
}

void Bluetooth::_Start()
{
    _InitOnce();

    *AOP::PrintNum(_settings.GetId(), localName + 4) = 0;
    Serial.println(localName);
    Bluefruit.setName(localName);

    // Rebuild every time, as the name may have changed
    Bluefruit.Advertising.clearData();
    Bluefruit.ScanResponse.clearData();
    Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
    Bluefruit.Advertising.addService(shellSvc);
    Bluefruit.ScanResponse.addName();

    _outBuffer.Clear();
    active.store(true);

    xTaskCreate(_TaskEntry, "ble_tx", 1024 /* words */, this, TASK_PRIO_LOW,
                const_cast<TaskHandle_t *>(&_taskHandle));
    _outMux.SetClient(this);

    Bluefruit.Advertising.restartOnDisconnect(true);
    Bluefruit.Advertising.start(0);  // no timeout

    Serial.println("BLE started");
}

void Bluetooth::_Stop()
{
    active.store(false);
    _outMux.SetClient(nullptr);

    // Bluefruit has no deinit: go quiet instead
    Bluefruit.Advertising.restartOnDisconnect(false);
    if (Bluefruit.Advertising.isRunning()) {
        Bluefruit.Advertising.stop();
    }

    if (Bluefruit.connected()) {
        Bluefruit.disconnect(Bluefruit.connHandle());
        for (int i = 0; i < 100 && Bluefruit.connected(); ++i) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }

    Serial.println("BLE stopped");
}

void Bluetooth::Write(const uint8_t *buffer, size_t size)
{
    if (_stopRequested.load() || !_taskHandle) {
        return;
    }

    HAL::LockGuard{_txMutex}, _outBuffer.Add(buffer, size);

    xSemaphoreGive(_txSignal);  // wake TX task
}

unsigned Bluetooth::GetInactivitySeconds()
{
    return (millis() - _lastStdinTimeMs.load()) / 1000;
}

} //namespace Nrf52;
