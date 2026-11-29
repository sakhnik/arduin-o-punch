// Talks to bluetoothd over the system D-Bus using GDBus (GIO):
//   * exports a GATT application (shell service with stdin/stdout characteristics)
//   * exports an LE advertisement carrying the service UUID and the local name
//
// Build:  g++ ... $(pkg-config --cflags --libs gio-2.0) -pthread
// Run as root or as a member of the `bluetooth` group (D-Bus policy of org.bluez).

#include "Bluetooth.hpp"
#include "../app/Bluetooth.hpp"
#include "../app/Settings.hpp"
#include "../app/Shell.hpp"
#include "aop/Utils.hpp"
#include "hal/time.hpp"

#include <gio/gio.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>
#include <future>
#include <vector>
#include <cassert>

namespace Native {
namespace {

const char *APP_PATH      = "/org/aop";
const char *SERVICE_PATH  = "/org/aop/service0";
const char *STDIN_PATH    = "/org/aop/service0/char0";
const char *STDOUT_PATH   = "/org/aop/service0/char1";
const char *STDIN_DESC    = "/org/aop/service0/char0/desc0";
const char *STDOUT_DESC   = "/org/aop/service0/char1/desc0";
const char *ADV_PATH      = "/org/aop/adv0";

const char *IFACE_OBJMGR  = "org.freedesktop.DBus.ObjectManager";
const char *IFACE_PROPS   = "org.freedesktop.DBus.Properties";
const char *IFACE_SERVICE = "org.bluez.GattService1";
const char *IFACE_CHR     = "org.bluez.GattCharacteristic1";
const char *IFACE_DESC    = "org.bluez.GattDescriptor1";
const char *IFACE_ADV     = "org.bluez.LEAdvertisement1";

const char *INTROSPECTION_XML = R"(
<node>
  <interface name='org.freedesktop.DBus.ObjectManager'>
    <method name='GetManagedObjects'>
      <arg type='a{oa{sa{sv}}}' name='objects' direction='out'/>
    </method>
  </interface>
  <interface name='org.bluez.GattService1'>
    <property name='UUID' type='s' access='read'/>
    <property name='Primary' type='b' access='read'/>
  </interface>
  <interface name='org.bluez.GattCharacteristic1'>
    <method name='ReadValue'>
      <arg type='a{sv}' name='options' direction='in'/>
      <arg type='ay' name='value' direction='out'/>
    </method>
    <method name='WriteValue'>
      <arg type='ay' name='value' direction='in'/>
      <arg type='a{sv}' name='options' direction='in'/>
    </method>
    <method name='StartNotify'/>
    <method name='StopNotify'/>
    <property name='UUID' type='s' access='read'/>
    <property name='Service' type='o' access='read'/>
    <property name='Flags' type='as' access='read'/>
    <property name='Notifying' type='b' access='read'/>
    <property name='Value' type='ay' access='read'/>
  </interface>
  <interface name='org.bluez.GattDescriptor1'>
    <method name='ReadValue'>
      <arg type='a{sv}' name='options' direction='in'/>
      <arg type='ay' name='value' direction='out'/>
    </method>
    <property name='UUID' type='s' access='read'/>
    <property name='Characteristic' type='o' access='read'/>
    <property name='Flags' type='as' access='read'/>
  </interface>
  <interface name='org.bluez.LEAdvertisement1'>
    <method name='Release'/>
    <property name='Type' type='s' access='read'/>
    <property name='ServiceUUIDs' type='as' access='read'/>
    <property name='LocalName' type='s' access='read'/>
  </interface>
</node>
)";

GVariant *EmptyDict()
{
    GVariantBuilder b;
    g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
    return g_variant_builder_end(&b);
}

GVariant *Bytes(const uint8_t *data, size_t size)
{
    return g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, data, size, 1);
}

GVariant *StrV(std::initializer_list<const char *> items)
{
    std::vector<const char *> v(items);
    v.push_back(nullptr);
    return g_variant_new_strv(v.data(), -1);
}

} // namespace

// Owns the D-Bus connection, GLib main loop thread and exported GATT objects.
class GattServer
{
public:
    using StdinCb = std::function<void(const uint8_t *, size_t)>;

    GattServer(std::string adapterPath, std::string localName, StdinCb onStdin)
        : _adapter{std::move(adapterPath)}
        , _localName{std::move(localName)}
        , _onStdin{std::move(onStdin)}
    {
    }

    ~GattServer() { Stop(); }

    bool Start()
    {
        std::promise<bool> ready;
        auto readyFuture = ready.get_future();
        _loopThread = std::thread(&GattServer::LoopMain, this, std::move(ready));
        if (!readyFuture.get()) {
            _loopThread.join();
            return false;
        }

        // Make sure the adapter is on (ignore failure: it may already be, or be managed elsewhere)
        GError *err = nullptr;
        GVariant *r = g_dbus_connection_call_sync(
            _conn, "org.bluez", _adapter.c_str(), IFACE_PROPS, "Set",
            g_variant_new("(ssv)", "org.bluez.Adapter1", "Powered", g_variant_new_boolean(TRUE)),
            nullptr, G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, &err);
        if (r) g_variant_unref(r);
        g_clear_error(&err);

        // BlueZ calls back into GetManagedObjects; the loop thread serves it.
        if (!Call("org.bluez.GattManager1", "RegisterApplication",
                  g_variant_new("(o@a{sv})", APP_PATH, EmptyDict()))) {
            Stop();
            return false;
        }
        _appRegistered = true;

        if (!Call("org.bluez.LEAdvertisingManager1", "RegisterAdvertisement",
                  g_variant_new("(o@a{sv})", ADV_PATH, EmptyDict()))) {
            Stop();
            return false;
        }
        _advRegistered = true;
        return true;
    }

    void Stop()
    {
        if (_conn) {
            if (_advRegistered) {
                Call("org.bluez.LEAdvertisingManager1", "UnregisterAdvertisement",
                     g_variant_new("(o)", ADV_PATH));
                _advRegistered = false;
            }
            if (_appRegistered) {
                Call("org.bluez.GattManager1", "UnregisterApplication",
                     g_variant_new("(o)", APP_PATH));
                _appRegistered = false;
            }
        }
        _notifying.store(false);

        if (_loopThread.joinable()) {
            // Idle source so that quit is not lost if the loop hasn't started running yet
            g_main_context_invoke(_ctx, [](gpointer loop) -> gboolean {
                g_main_loop_quit(static_cast<GMainLoop *>(loop));
                return G_SOURCE_REMOVE;
            }, _loop);
            _loopThread.join();
        }
    }

    bool IsSubscribed() const { return _notifying.load(); }
    unsigned Mtu() const { return _mtu.load(); }

    // Thread-safe: may be called from the TX thread
    void Notify(const uint8_t *data, size_t size)
    {
        if (!_notifying.load() || !_conn) {
            return;
        }
        {
            std::lock_guard<std::mutex> lk(_valueMutex);
            _value.assign(data, data + size);
        }

        GVariantBuilder changed;
        g_variant_builder_init(&changed, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&changed, "{sv}", "Value", Bytes(data, size));

        GError *err = nullptr;
        g_dbus_connection_emit_signal(
            _conn, nullptr, STDOUT_PATH, IFACE_PROPS, "PropertiesChanged",
            g_variant_new("(s@a{sv}@as)", IFACE_CHR,
                          g_variant_builder_end(&changed),
                          g_variant_new_strv(nullptr, 0)),
            &err);
        if (err) {
            std::fprintf(stderr, "BLE notify failed: %s\n", err->message);
            g_error_free(err);
        }
    }

private:
    std::string _adapter;
    std::string _localName;
    StdinCb _onStdin;

    GDBusConnection *_conn = nullptr;
    GDBusNodeInfo *_node = nullptr;
    GMainContext *_ctx = nullptr;
    GMainLoop *_loop = nullptr;
    std::thread _loopThread;
    std::vector<guint> _regIds;

    bool _appRegistered = false;
    bool _advRegistered = false;

    std::atomic<bool> _notifying{false};
    std::atomic<unsigned> _mtu{23};
    std::mutex _valueMutex;
    std::vector<uint8_t> _value;

    // ---- helpers ---------------------------------------------------------

    bool Call(const char *iface, const char *method, GVariant *params)
    {
        GError *err = nullptr;
        GVariant *r = g_dbus_connection_call_sync(
            _conn, "org.bluez", _adapter.c_str(), iface, method, params,
            nullptr, G_DBUS_CALL_FLAGS_NONE, 10000, nullptr, &err);
        if (!r) {
            std::fprintf(stderr, "BlueZ %s.%s failed: %s\n", iface, method,
                         err ? err->message : "?");
            g_clear_error(&err);
            return false;
        }
        g_variant_unref(r);
        return true;
    }

    bool Register(const char *path, const char *iface)
    {
        GError *err = nullptr;
        static const GDBusInterfaceVTable vtable = {
            &GattServer::OnMethodCall, &GattServer::OnGetProperty, nullptr, {}};
        guint id = g_dbus_connection_register_object(
            _conn, path, g_dbus_node_info_lookup_interface(_node, iface),
            &vtable, this, nullptr, &err);
        if (!id) {
            std::fprintf(stderr, "Failed to export %s (%s): %s\n", path, iface,
                         err ? err->message : "?");
            g_clear_error(&err);
            return false;
        }
        _regIds.push_back(id);
        return true;
    }

    // Runs in the loop thread: all callbacks are dispatched in its context.
    void LoopMain(std::promise<bool> ready)
    {
        _ctx = g_main_context_new();
        g_main_context_push_thread_default(_ctx);
        _loop = g_main_loop_new(_ctx, FALSE);

        bool ok = Export();
        ready.set_value(ok);
        if (ok) {
            g_main_loop_run(_loop);
        }
        Unexport();

        g_main_loop_unref(_loop);
        g_main_context_pop_thread_default(_ctx);
        g_main_context_unref(_ctx);
        _loop = nullptr;
        _ctx = nullptr;
    }

    bool Export()
    {
        GError *err = nullptr;

        gchar *addr = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SYSTEM, nullptr, &err);
        if (!addr) {
            std::fprintf(stderr, "No system bus: %s\n", err ? err->message : "?");
            g_clear_error(&err);
            return false;
        }
        _conn = g_dbus_connection_new_for_address_sync(
            addr,
            static_cast<GDBusConnectionFlags>(
                G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
            nullptr, nullptr, &err);
        g_free(addr);
        if (!_conn) {
            std::fprintf(stderr, "D-Bus connect failed: %s\n", err ? err->message : "?");
            g_clear_error(&err);
            return false;
        }

        _node = g_dbus_node_info_new_for_xml(INTROSPECTION_XML, &err);
        if (!_node) {
            std::fprintf(stderr, "Bad introspection XML: %s\n", err ? err->message : "?");
            g_clear_error(&err);
            return false;
        }

        return Register(APP_PATH, IFACE_OBJMGR)
            && Register(SERVICE_PATH, IFACE_SERVICE)
            && Register(STDIN_PATH, IFACE_CHR)
            && Register(STDOUT_PATH, IFACE_CHR)
            && Register(STDIN_DESC, IFACE_DESC)
            && Register(STDOUT_DESC, IFACE_DESC)
            && Register(ADV_PATH, IFACE_ADV);
    }

    void Unexport()
    {
        if (_conn) {
            for (guint id : _regIds) {
                g_dbus_connection_unregister_object(_conn, id);
            }
            _regIds.clear();
            g_dbus_connection_close_sync(_conn, nullptr, nullptr);
            g_object_unref(_conn);
            _conn = nullptr;
        }
        if (_node) {
            g_dbus_node_info_unref(_node);
            _node = nullptr;
        }
    }

    // ---- property sets ---------------------------------------------------

    static GVariant *ServiceProps()
    {
        GVariantBuilder b;
        g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&b, "{sv}", "UUID", g_variant_new_string(::Bluetooth::SHELL_SERVICE_UUID));
        g_variant_builder_add(&b, "{sv}", "Primary", g_variant_new_boolean(TRUE));
        return g_variant_builder_end(&b);
    }

    static GVariant *CharProps(bool isStdin)
    {
        GVariantBuilder b;
        g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&b, "{sv}", "UUID",
            g_variant_new_string(isStdin ? ::Bluetooth::SHELL_STDIN_UUID : ::Bluetooth::SHELL_STDOUT_UUID));
        g_variant_builder_add(&b, "{sv}", "Service", g_variant_new_object_path(SERVICE_PATH));
        g_variant_builder_add(&b, "{sv}", "Flags",
            isStdin ? StrV({"write"}) : StrV({"notify"}));
        return g_variant_builder_end(&b);
    }

    static GVariant *DescProps(bool isStdin)
    {
        GVariantBuilder b;
        g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&b, "{sv}", "UUID", g_variant_new_string(::Bluetooth::USER_DESC_UUID));
        g_variant_builder_add(&b, "{sv}", "Characteristic",
            g_variant_new_object_path(isStdin ? STDIN_PATH : STDOUT_PATH));
        g_variant_builder_add(&b, "{sv}", "Flags", StrV({"read"}));
        return g_variant_builder_end(&b);
    }

    GVariant *ManagedObjects()
    {
        auto entry = [](GVariantBuilder *objs, const char *path, const char *iface, GVariant *props) {
            GVariantBuilder ifaces;
            g_variant_builder_init(&ifaces, G_VARIANT_TYPE("a{sa{sv}}"));
            g_variant_builder_add(&ifaces, "{s@a{sv}}", iface, props);
            g_variant_builder_add(objs, "{o@a{sa{sv}}}", path, g_variant_builder_end(&ifaces));
        };

        GVariantBuilder objs;
        g_variant_builder_init(&objs, G_VARIANT_TYPE("a{oa{sa{sv}}}"));
        entry(&objs, SERVICE_PATH, IFACE_SERVICE, ServiceProps());
        entry(&objs, STDIN_PATH,   IFACE_CHR,     CharProps(true));
        entry(&objs, STDOUT_PATH,  IFACE_CHR,     CharProps(false));
        entry(&objs, STDIN_DESC,   IFACE_DESC,    DescProps(true));
        entry(&objs, STDOUT_DESC,  IFACE_DESC,    DescProps(false));
        return g_variant_new("(@a{oa{sa{sv}}})", g_variant_builder_end(&objs));
    }

    // ---- D-Bus callbacks -------------------------------------------------

    static void OnMethodCall(GDBusConnection *, const gchar *, const gchar *path,
                             const gchar *iface, const gchar *method, GVariant *params,
                             GDBusMethodInvocation *inv, gpointer self)
    {
        static_cast<GattServer *>(self)->HandleCall(path, iface, method, params, inv);
    }

    static GVariant *OnGetProperty(GDBusConnection *, const gchar *, const gchar *path,
                                   const gchar *, const gchar *prop, GError **, gpointer self)
    {
        return static_cast<GattServer *>(self)->HandleGet(path, prop);
    }

    void HandleCall(const char *path, const char *iface, const char *method,
                    GVariant *params, GDBusMethodInvocation *inv)
    {
        const std::string p = path;
        const std::string m = method;

        if (!std::strcmp(iface, IFACE_OBJMGR) && m == "GetManagedObjects") {
            g_dbus_method_invocation_return_value(inv, ManagedObjects());
        }
        else if (!std::strcmp(iface, IFACE_CHR)) {
            if (m == "WriteValue" && p == STDIN_PATH) {
                GVariant *data = nullptr, *opts = nullptr;
                g_variant_get(params, "(@ay@a{sv})", &data, &opts);

                if (GVariant *mtu = g_variant_lookup_value(opts, "mtu", G_VARIANT_TYPE_UINT16)) {
                    _mtu.store(g_variant_get_uint16(mtu));
                    g_variant_unref(mtu);
                }
                gsize n = 0;
                auto bytes = static_cast<const uint8_t *>(g_variant_get_fixed_array(data, &n, 1));
                if (n && _onStdin) {
                    _onStdin(bytes, n);
                }
                g_variant_unref(data);
                g_variant_unref(opts);
                g_dbus_method_invocation_return_value(inv, nullptr);
            }
            else if (m == "ReadValue") {
                std::vector<uint8_t> v;
                if (p == STDOUT_PATH) {
                    std::lock_guard<std::mutex> lk(_valueMutex);
                    v = _value;
                }
                g_dbus_method_invocation_return_value(
                    inv, g_variant_new("(@ay)", Bytes(v.data(), v.size())));
            }
            else if (m == "StartNotify" && p == STDOUT_PATH) {
                _notifying.store(true);
                g_dbus_method_invocation_return_value(inv, nullptr);
            }
            else if (m == "StopNotify" && p == STDOUT_PATH) {
                _notifying.store(false);
                g_dbus_method_invocation_return_value(inv, nullptr);
            }
            else {
                g_dbus_method_invocation_return_dbus_error(
                    inv, "org.bluez.Error.NotSupported", "Not supported");
            }
        }
        else if (!std::strcmp(iface, IFACE_DESC) && m == "ReadValue") {
            const char *text = (p == STDIN_DESC) ? "stdin" : "stdout";
            g_dbus_method_invocation_return_value(
                inv, g_variant_new("(@ay)", Bytes(reinterpret_cast<const uint8_t *>(text),
                                                   std::strlen(text))));
        }
        else if (!std::strcmp(iface, IFACE_ADV) && m == "Release") {
            std::fprintf(stderr, "BLE advertisement released by BlueZ\n");
            g_dbus_method_invocation_return_value(inv, nullptr);
        }
        else {
            g_dbus_method_invocation_return_dbus_error(
                inv, "org.bluez.Error.NotSupported", "Not supported");
        }
    }

    GVariant *HandleGet(const char *path, const char *prop)
    {
        const std::string p = path;
        const std::string n = prop;

        if (p == SERVICE_PATH) {
            if (n == "UUID")    return g_variant_new_string(::Bluetooth::SHELL_SERVICE_UUID);
            if (n == "Primary") return g_variant_new_boolean(TRUE);
        }
        else if (p == STDIN_PATH || p == STDOUT_PATH) {
            const bool isStdin = (p == STDIN_PATH);
            if (n == "UUID")    return g_variant_new_string(isStdin ? ::Bluetooth::SHELL_STDIN_UUID : ::Bluetooth::SHELL_STDOUT_UUID);
            if (n == "Service") return g_variant_new_object_path(SERVICE_PATH);
            if (n == "Flags")   return isStdin ? StrV({"write"}) : StrV({"notify"});
            if (n == "Notifying") return g_variant_new_boolean(!isStdin && _notifying.load());
            if (n == "Value") {
                std::vector<uint8_t> v;
                if (!isStdin) {
                    std::lock_guard<std::mutex> lk(_valueMutex);
                    v = _value;
                }
                return Bytes(v.data(), v.size());
            }
        }
        else if (p == STDIN_DESC || p == STDOUT_DESC) {
            if (n == "UUID")  return g_variant_new_string(::Bluetooth::USER_DESC_UUID);
            if (n == "Flags") return StrV({"read"});
            if (n == "Characteristic")
                return g_variant_new_object_path(p == STDIN_DESC ? STDIN_PATH : STDOUT_PATH);
        }
        else if (p == ADV_PATH) {
            if (n == "Type")         return g_variant_new_string("peripheral");
            if (n == "ServiceUUIDs") return StrV({::Bluetooth::SHELL_SERVICE_UUID});
            if (n == "LocalName")    return g_variant_new_string(_localName.c_str());
        }
        return nullptr;
    }
};

// ===========================================================================

Bluetooth::Bluetooth(OutMux &outMux, Settings &settings, Shell &shell, std::string adapterPath)
    : _outMux{outMux}
    , _settings{settings}
    , _shell{shell}
    , _adapterPath{std::move(adapterPath)}
{
}

Bluetooth::~Bluetooth()
{
    if (_running.load()) {
        SwitchOff();
    }
}

void Bluetooth::Setup()
{
    _lastStdinTimeMs.store(HAL::Millis());
}

void Bluetooth::SwitchOn()
{
    assert(!_running.load());

    _stopRequested.store(false);
    _lastStdinTimeMs.store(HAL::Millis());

    if (!_Start()) {
        std::fprintf(stderr, "BLE failed to start\n");
    }
}

void Bluetooth::SwitchOff()
{
    assert(_running.load());

    _stopRequested.store(true);
    _running.store(false);
    {
        std::lock_guard<std::mutex> lk(_txMutex);
        _txPending = true;
    }
    _txCv.notify_one();

    if (_txThread.joinable()) {
        _txThread.join();
    }

    _Stop();
}

void Bluetooth::_Task()
{
    std::vector<uint8_t> buf;

    while (!_stopRequested.load()) {

        // Wait until there is something to send
        {
            std::unique_lock<std::mutex> lk(_txMutex);
            _txCv.wait(lk, [this] { return _txPending || _stopRequested.load(); });
            _txPending = false;
        }

        while (!_stopRequested.load()) {

            const size_t chunkSize = std::max<size_t>(20, _gatt->Mtu() - 3);

            {
                std::lock_guard<std::mutex> lk(_txMutex);
                auto chunk = _outBuffer.Get(chunkSize);
                buf.assign(chunk.data, chunk.data + chunk.size);
            }
            if (buf.empty()) {
                break;
            }

            // Dropped silently if nobody has subscribed to stdout
            _gatt->Notify(buf.data(), buf.size());

            // pacing
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
}

bool Bluetooth::_Start()
{
    char localName[16] = "AOP ";
    *AOP::PrintNum(_settings.GetId(), localName + 4) = 0;
    std::fprintf(stderr, "%s\n", localName);

    _gatt = std::make_unique<GattServer>(
        _adapterPath, localName,
        [this](const uint8_t *data, size_t size) {
            _shell.ProcessInput(data, size);
            _lastStdinTimeMs.store(HAL::Millis());
        });

    if (!_gatt->Start()) {
        _gatt.reset();
        return false;
    }

    {
        std::lock_guard<std::mutex> lk(_txMutex);
        _outBuffer.Clear();
        _txPending = false;
    }
    _outMux.SetClient(this);

    _running.store(true);
    _txThread = std::thread(&Bluetooth::_Task, this);

    std::fprintf(stderr, "BLE started\n");
    return true;
}

void Bluetooth::_Stop()
{
    _outMux.SetClient(nullptr);
    _settings.Unsubscribe(_subscription_handle);
    _subscription_handle = -1;

    if (_gatt) {
        _gatt->Stop();
        _gatt.reset();
    }

    std::fprintf(stderr, "BLE stopped\n");
}

void Bluetooth::Write(const uint8_t *buffer, size_t size)
{
    if (_stopRequested.load() || !_running.load()) {
        return;
    }

    {
        std::lock_guard<std::mutex> lk(_txMutex);
        _outBuffer.Add(buffer, size);
        _txPending = true;
    }
    _txCv.notify_one();  // wake TX thread
}

unsigned Bluetooth::GetInactivitySeconds()
{
    return (HAL::Millis() - _lastStdinTimeMs.load()) / 1000;
}

} //namespace Native;
