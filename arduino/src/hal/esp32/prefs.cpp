#include "hal/prefs.hpp"
#include <Preferences.h>

namespace HAL {

Preferences prefs;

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

Prefs::Prefs()
{
}

Prefs::~Prefs()
{
}

uint8_t Prefs::GetId()
{
    prefs.begin(PREF_CONFIG, true);
    auto val = prefs.getUChar(PREF_ID, ID_DEFAULT);
    prefs.end();
    return val;
}

void Prefs::PutId(uint8_t val)
{
    prefs.begin(PREF_CONFIG, false);
    prefs.putUChar(PREF_ID, val);
    prefs.end();
}

void Prefs::GetKey(KeyT &key)
{
    prefs.begin(PREF_CONFIG, true);
    prefs.getBytes(PREF_KEY, key.data(), key.size());
    prefs.end();
}

void Prefs::PutKey(const KeyT &key)
{
    prefs.begin(PREF_CONFIG, false);
    prefs.putBytes(PREF_KEY, key.data(), key.size());
    prefs.end();
}

void Prefs::GetKnownKeys(KeysT &keys)
{
    prefs.begin(PREF_CONFIG, true);
    auto prevKeysLen = prefs.getBytesLength(PREF_KNOWN_KEYS);
    auto prevKeysSize = prevKeysLen / KEY_SIZE;
    keys.resize(prevKeysSize + 1);
    prefs.getBytes(PREF_KNOWN_KEYS, reinterpret_cast<uint8_t *>(keys.data()), prevKeysLen);
    keys.resize(prevKeysSize);
    prefs.end();
}

void Prefs::PutKnownKeys(const KeysT &keys)
{
    prefs.begin(PREF_CONFIG, false);
    prefs.putBytes(PREF_KNOWN_KEYS, keys.data(), KEY_SIZE * keys.size());
    prefs.end();
}

uint16_t Prefs::GetTActM()
{
    prefs.begin(PREF_CONFIG, true);
    auto val = prefs.getUShort(PREF_T_ACT_M, T_ACT_M_DEFAULT);
    prefs.end();
    return val;
}

void Prefs::PutTActM(uint16_t val)
{
    prefs.begin(PREF_CONFIG, false);
    prefs.putUShort(PREF_T_ACT_M, val);
    prefs.end();
}

uint16_t Prefs::GetTEcoM()
{
    prefs.begin(PREF_CONFIG, true);
    auto val = prefs.getUShort(PREF_T_ECO_M, T_ECO_M_DEFAULT);
    prefs.end();
    return val;
}

void Prefs::PutTEcoM(uint16_t val)
{
    prefs.begin(PREF_CONFIG, false);
    prefs.putUShort(PREF_T_ECO_M, val);
    prefs.end();
}

std::string Prefs::GetWifiSsid()
{
    prefs.begin(PREF_CONFIG, true);
    auto val = prefs.getString(PREF_WIFI_SSID);
    prefs.end();
    return val.c_str();
}

void Prefs::PutWifiSsid(const std::string &val)
{
    prefs.begin(PREF_CONFIG, false);
    prefs.putString(PREF_WIFI_SSID, val.c_str());
    prefs.end();
}

std::string Prefs::GetWifiPass()
{
    prefs.begin(PREF_CONFIG, true);
    auto val = prefs.getString(PREF_WIFI_PASS);
    prefs.end();
    return val.c_str();
}

void Prefs::PutWifiPass(const std::string &val)
{
    prefs.begin(PREF_CONFIG, false);
    prefs.putString(PREF_WIFI_PASS, val.c_str());
    prefs.end();
}

uint32_t Prefs::GetPrevTransition(uint32_t def)
{
    prefs.begin(PREF_STATS, true);
    auto val = prefs.getULong(PREF_PREV_TRANSITION, def);
    prefs.end();
    return val;
}

void Prefs::PutPrevTransition(uint32_t val)
{
    prefs.begin(PREF_STATS, false);
    prefs.putULong(PREF_PREV_TRANSITION, val);
    prefs.end();
}

uint8_t Prefs::GetPrevMode(uint8_t def)
{
    prefs.begin(PREF_STATS, true);
    auto val = prefs.getUChar(PREF_PREV_MODE, def);
    prefs.end();
    return val;
}

void Prefs::PutPrevMode(uint8_t val)
{
    prefs.begin(PREF_STATS, false);
    prefs.putUChar(PREF_PREV_MODE, val);
    prefs.end();
}

void Prefs::GetPrevTimes(uint8_t *val, size_t size)
{
    prefs.begin(PREF_STATS, true);
    prefs.getBytes(PREF_TIMES, val, size);
    prefs.end();
}

void Prefs::PutPrevTimes(const uint8_t *val, size_t size)
{
    prefs.begin(PREF_STATS, false);
    prefs.putBytes(PREF_TIMES, val, size);
    prefs.end();
}

uint32_t Prefs::GetRtcOffset(uint32_t def)
{
    return def;
}

void Prefs::PutRtcOffset(uint32_t val)
{
}

} //namespace HAL;
