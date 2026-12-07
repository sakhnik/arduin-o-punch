#include "Bluetooth.hpp"
#include "ShellService.h"
#include "../app/Bluetooth.hpp"
#include "../app/Settings.hpp"
#include "../app/Shell.hpp"
#include "aop/Utils.hpp"

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/util.h>
#include <soc.h>

#include <algorithm>
#include <cstring>

LOG_MODULE_REGISTER(ble, LOG_LEVEL_INF);

namespace Nrf {
namespace {

constexpr size_t MAX_CHUNK = 244;   // 247 MTU - 3

K_THREAD_STACK_DEFINE(txStack, 4096);
K_MUTEX_DEFINE(connMutex);

Bluetooth *instance = nullptr;
bt_conn *currentConn = nullptr;
std::atomic<bool> active{false};
char localName[16] = "AOP ";

const bt_le_adv_param advParam = BT_LE_ADV_PARAM_INIT(
    BT_LE_ADV_OPT_CONN, BT_GAP_ADV_FAST_INT_MIN_2, BT_GAP_ADV_FAST_INT_MAX_2, nullptr);

const uint8_t advFlags = BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR;

void StartAdvertising(k_work *)
{
    if (!active.load()) {
        return;
    }
    const bt_data ad[] = {
        BT_DATA(BT_DATA_FLAGS, &advFlags, 1),
        BT_DATA(BT_DATA_UUID128_ALL, shell_svc_uuid.val, 16),
    };
    const bt_data sd[] = {
        BT_DATA(BT_DATA_NAME_COMPLETE, localName, static_cast<uint8_t>(strlen(localName))),
    };
    int err = bt_le_adv_start(&advParam, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));
    if (err && err != -EALREADY) {
        LOG_ERR("Advertising failed: %d", err);
    }
}

K_WORK_DEFINE(advWork, StartAdvertising);

void OnConnected(bt_conn *conn, uint8_t err)
{
    if (err) {
        return;
    }
    k_mutex_lock(&connMutex, K_FOREVER);
    currentConn = bt_conn_ref(conn);
    k_mutex_unlock(&connMutex);
}

void OnDisconnected(bt_conn *conn, uint8_t)
{
    k_mutex_lock(&connMutex, K_FOREVER);
    if (currentConn == conn) {
        bt_conn_unref(currentConn);
        currentConn = nullptr;
    }
    k_mutex_unlock(&connMutex);
}

// The connection object is free again: safe to advertise
void OnRecycled()
{
    if (active.load()) {
        k_work_submit(&advWork);
    }
}

BT_CONN_CB_DEFINE(connCallbacks) = {
    .connected = OnConnected,
    .disconnected = OnDisconnected,
    .recycled = OnRecycled,
};

bt_conn *GetConn()
{
    k_mutex_lock(&connMutex, K_FOREVER);
    bt_conn *conn = currentConn ? bt_conn_ref(currentConn) : nullptr;
    k_mutex_unlock(&connMutex);
    return conn;
}

// "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx" -> little-endian bytes
void ParseUuid(const char *str, bt_uuid_128 &uuid)
{
    size_t n = 0;
    for (; *str && n < 32; ++str) {
        uint8_t nibble;
        if (*str == '-' || char2hex(*str, &nibble)) {
            continue;
        }
        uint8_t &byte = uuid.val[15 - n / 2];
        byte = (n % 2) ? (byte | nibble) : (nibble << 4);
        ++n;
    }
    __ASSERT(n == 32, "128-bit UUID expected");
}

} // namespace

extern "C" void shell_svc_on_stdin(const uint8_t *data, uint16_t len)
{
    if (instance && active.load()) {
        instance->OnStdin(data, len);
    }
}

Bluetooth::Bluetooth(OutMux &outMux, Settings &settings, Shell &shell)
    : _outMux{outMux}
    , _settings{settings}
    , _shell{shell}
{
}

void Bluetooth::Setup()
{
    instance = this;
    k_mutex_init(&_txMutex);
    k_sem_init(&_txSignal, 0, 1);
    _lastStdinTimeMs.store(k_uptime_get_32());

    ParseUuid(::Bluetooth::SHELL_SERVICE_UUID, shell_svc_uuid);
    ParseUuid(::Bluetooth::SHELL_STDIN_UUID, shell_stdin_uuid);
    ParseUuid(::Bluetooth::SHELL_STDOUT_UUID, shell_stdout_uuid);
}

void Bluetooth::SwitchOn()
{
    __ASSERT_NO_MSG(!_running.load());

    _stopRequested.store(false);
    _lastStdinTimeMs.store(k_uptime_get_32());
    _Start();
}

void Bluetooth::SwitchOff()
{
    if (!_running.load()) {
        return;
    }
    _outMux.SetClient(nullptr);
    _stopRequested.store(true);
    k_sem_give(&_txSignal);
    k_thread_join(&_thread, K_FOREVER);
    _running.store(false);

    _Stop();
}

void Bluetooth::OnStdin(const uint8_t *data, size_t size)
{
    _shell.ProcessInput(data, size);
    _lastStdinTimeMs.store(k_uptime_get_32());
}

void Bluetooth::_TaskEntry(void *self, void *, void *)
{
    static_cast<Bluetooth *>(self)->_Task();
}

void Bluetooth::_Task()
{
    uint8_t data[MAX_CHUNK];

    while (!_stopRequested.load()) {

        k_sem_take(&_txSignal, K_FOREVER);

        while (!_stopRequested.load()) {

            bt_conn *conn = GetConn();
            size_t chunkSize = 20;
            if (conn) {
                chunkSize = std::clamp<size_t>(bt_gatt_get_mtu(conn) - 3, 20, MAX_CHUNK);
            }

            // Copy under the lock so Write() can't overwrite the chunk
            k_mutex_lock(&_txMutex, K_FOREVER);
            auto chunk = _outBuffer.Get(chunkSize);
            size_t size = chunk.size;
            if (size) {
                memcpy(data, chunk.data, size);
            }
            k_mutex_unlock(&_txMutex);

            if (conn) {
                if (size) {
                    shell_svc_notify(conn, data, size);
                }
                bt_conn_unref(conn);
            }
            if (!size) {
                break;
            }

            k_msleep(5);  // pacing
        }
    }
}

bool Bluetooth::_Start()
{
    int err = bt_enable(nullptr);
    if (err) {
        LOG_ERR("bt_enable failed: %d", err);
        return false;
    }

    *AOP::PrintNum(_settings.GetId(), localName + 4) = 0;
    bt_set_name(localName);

    active.store(true);
    StartAdvertising(nullptr);

    _outBuffer.Clear();
    k_sem_reset(&_txSignal);
    k_thread_create(&_thread, txStack, K_THREAD_STACK_SIZEOF(txStack),
                    _TaskEntry, this, nullptr, nullptr,
                    K_PRIO_PREEMPT(7), 0, K_NO_WAIT);
    k_thread_name_set(&_thread, "ble_tx");
    _running.store(true);
    _outMux.SetClient(this);

    LOG_INF("BLE started: %s", localName);
    return true;
}

void Bluetooth::_Stop()
{
    active.store(false);
    k_work_sync sync;
    k_work_cancel_sync(&advWork, &sync);
    bt_le_adv_stop();

    if (bt_conn *conn = GetConn()) {
        bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
        bt_conn_unref(conn);
        // Wait up to 1 s for the disconnection
        for (int i = 0; i < 100; ++i) {
            bt_conn *c = GetConn();
            if (!c) {
                break;
            }
            bt_conn_unref(c);
            k_msleep(10);
        }
    }

    int err = bt_disable();
    if (err) {
        LOG_ERR("bt_disable failed: %d", err);
    }
    LOG_INF("BLE stopped");
}

void Bluetooth::Write(const uint8_t *buffer, size_t size)
{
    if (_stopRequested.load() || !_running.load()) {
        return;
    }

    k_mutex_lock(&_txMutex, K_FOREVER);
    _outBuffer.Add(buffer, size);
    k_mutex_unlock(&_txMutex);

    k_sem_give(&_txSignal);
}

unsigned Bluetooth::GetInactivitySeconds()
{
    return (k_uptime_get_32() - _lastStdinTimeMs.load()) / 1000;
}

void Bluetooth::EnterOtaDfu()
{
    constexpr uint8_t DFU_MAGIC_OTA_RESET = 0xA8;
    NRF_POWER->GPREGRET = DFU_MAGIC_OTA_RESET;
    sys_reboot(DFU_MAGIC_OTA_RESET);
    CODE_UNREACHABLE;
}

} //namespace Nrf
