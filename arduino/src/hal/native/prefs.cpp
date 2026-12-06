#include "hal/prefs.hpp"

#include <sqlite3.h>
#include <cstring>
#include <stdexcept>

namespace HAL {

constexpr const char *const PREF_CONFIG = "config";
constexpr const char *const PREF_ID = "id";
constexpr const char *const PREF_KEY = "key";
constexpr const char *const PREF_KNOWN_KEYS = "known-keys";
constexpr const char *const PREF_T_ACT_M = "t-act";
constexpr const char *const PREF_T_ECO_M = "t-eco";
constexpr const char *const PREF_WIFI_SSID = "wifi-ssid";
constexpr const char *const PREF_WIFI_PASS = "wifi-pass";

constexpr const char *const PREF_STATS = "stats";
constexpr const char *const PREF_PREV_TRANSITION = "prev-trans";
constexpr const char *const PREF_PREV_MODE = "prev-mode";
constexpr const char *const PREF_TIMES = "times";

static constexpr const char *RTC_PREFS_NAMESPACE = "rtc";
static constexpr const char *RTC_PREFS_OFFSET_KEY = "offset";

static sqlite3 *db = nullptr;

static void Exec(const char *sql)
{
    char *error = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &error) != SQLITE_OK) {
        std::string msg = error ? error : sqlite3_errmsg(db);
        sqlite3_free(error);
        throw std::runtime_error(msg);
    }
}

Prefs::Prefs()
{
    if (!db) {
        int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;

        if (sqlite3_open_v2("prefs.db", &db, flags, nullptr) != SQLITE_OK) {
            std::string msg = sqlite3_errmsg(db);
            sqlite3_close(db);
            db = nullptr;
            throw std::runtime_error(msg);
        }
    }

    Exec(
        "CREATE TABLE IF NOT EXISTS prefs ("
        "namespace TEXT NOT NULL,"
        "key TEXT NOT NULL,"
        "value BLOB NOT NULL,"
        "PRIMARY KEY(namespace, key)"
        ")"
    );
}

Prefs::~Prefs()
{
    // Database is shared between Prefs instances.
}

static bool ReadValue(const char *ns, const char *key, void *data, size_t size, size_t *actualSize = nullptr)
{
    sqlite3_stmt *stmt = nullptr;

    sqlite3_prepare_v2(
        db,
        "SELECT value FROM prefs WHERE namespace=? AND key=?",
        -1, &stmt, nullptr
    );

    sqlite3_bind_text(stmt, 1, ns, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, key, -1, SQLITE_TRANSIENT);

    bool found = false;

    if (sqlite3_step(stmt) == SQLITE_ROW) {
        int len = sqlite3_column_bytes(stmt, 0);
        const void *blob = sqlite3_column_blob(stmt, 0);

        if (actualSize)
            *actualSize = len;

        if (data && size)
            memcpy(data, blob, std::min(size, (size_t)len));

        found = true;
    }

    sqlite3_finalize(stmt);
    return found;
}

static void WriteValue(const char *ns, const char *key, const void *data, size_t size)
{
    sqlite3_stmt *stmt = nullptr;

    sqlite3_prepare_v2(
        db,
        "INSERT INTO prefs(namespace,key,value) VALUES(?,?,?) "
        "ON CONFLICT(namespace,key) DO UPDATE SET value=excluded.value",
        -1, &stmt, nullptr
    );

    sqlite3_bind_text(stmt, 1, ns, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, key, -1, SQLITE_TRANSIENT);
    sqlite3_bind_blob(stmt, 3, data, size, SQLITE_TRANSIENT);

    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
}

static std::string GetString(const char *name, const char *key)
{
    size_t size = 0;
    ReadValue(name, key, nullptr, 0, &size);
    if (!size)
        return {};

    std::string val(size, '\0');
    ReadValue(name, key, val.data(), size);
    return val;
}

uint8_t Prefs::GetId()
{
    uint8_t val;
    return ReadValue(PREF_CONFIG, PREF_ID, &val, sizeof(val)) ? val : ID_DEFAULT;
}

void Prefs::PutId(uint8_t val)
{
    WriteValue(PREF_CONFIG, PREF_ID, &val, sizeof(val));
}

void Prefs::GetKey(KeyT &key)
{
    ReadValue(PREF_CONFIG, PREF_KEY, key.data(), key.size());
}

void Prefs::PutKey(const KeyT &key)
{
    WriteValue(PREF_CONFIG, PREF_KEY, key.data(), key.size());
}

void Prefs::GetKnownKeys(KeysT &keys)
{
    size_t size = 0;
    ReadValue(PREF_CONFIG, PREF_KNOWN_KEYS, nullptr, 0, &size);
    auto prevKeysSize = size / KEY_SIZE;
    keys.resize(prevKeysSize + 1);
    ReadValue(PREF_CONFIG, PREF_KNOWN_KEYS, keys.data(), size);
    keys.resize(prevKeysSize);
}

void Prefs::PutKnownKeys(const KeysT &keys)
{
    WriteValue(PREF_CONFIG, PREF_KNOWN_KEYS, keys.data(), keys.size());
}

uint16_t Prefs::GetTActM()
{
    uint16_t val;
    return ReadValue(PREF_CONFIG, PREF_T_ACT_M, &val, sizeof(val)) ? val : T_ACT_M_DEFAULT;
}

void Prefs::PutTActM(uint16_t val)
{
    WriteValue(PREF_CONFIG, PREF_T_ACT_M, &val, sizeof(val));
}

uint16_t Prefs::GetTEcoM()
{
    uint16_t val;
    return ReadValue(PREF_CONFIG, PREF_T_ECO_M, &val, sizeof(val)) ? val : T_ECO_M_DEFAULT;
}

void Prefs::PutTEcoM(uint16_t val)
{
    WriteValue(PREF_CONFIG, PREF_T_ECO_M, &val, sizeof(val));
}

std::string Prefs::GetWifiSsid()
{
    return GetString(PREF_CONFIG, PREF_WIFI_SSID);
}

void Prefs::PutWifiSsid(const std::string &val)
{
    WriteValue(PREF_CONFIG, PREF_WIFI_SSID, val.data(), val.size());
}

std::string Prefs::GetWifiPass()
{
    return GetString(PREF_CONFIG, PREF_WIFI_PASS);
}

void Prefs::PutWifiPass(const std::string &val)
{
    WriteValue(PREF_CONFIG, PREF_WIFI_PASS, val.data(), val.size());
}

uint32_t Prefs::GetPrevTransition(uint32_t def)
{
    uint32_t val;
    return ReadValue(PREF_STATS, PREF_PREV_TRANSITION, &val, sizeof(val)) ? val : def;
}

void Prefs::PutPrevTransition(uint32_t val)
{
    WriteValue(PREF_STATS, PREF_PREV_TRANSITION, &val, sizeof(val));
}

uint8_t Prefs::GetPrevMode(uint8_t def)
{
    uint8_t val;
    return ReadValue(PREF_STATS, PREF_PREV_MODE, &val, sizeof(val)) ? val : def;
}

void Prefs::PutPrevMode(uint8_t val)
{
    WriteValue(PREF_STATS, PREF_PREV_MODE, &val, sizeof(val));
}

void Prefs::GetPrevTimes(uint8_t *val, size_t size)
{
    ReadValue(PREF_STATS, PREF_TIMES, val, size);
}

void Prefs::PutPrevTimes(const uint8_t *val, size_t size)
{
    WriteValue(PREF_STATS, PREF_TIMES, val, size);
}

uint32_t Prefs::GetRtcOffset(uint32_t def)
{
    uint32_t val;
    return ReadValue(RTC_PREFS_NAMESPACE, RTC_PREFS_OFFSET_KEY, &val, sizeof(val)) ? val : def;
}

void Prefs::PutRtcOffset(uint32_t val)
{
    WriteValue(RTC_PREFS_NAMESPACE, RTC_PREFS_OFFSET_KEY, &val, sizeof(val));
}

} // namespace HAL
