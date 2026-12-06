#include "hal/prefs.hpp"
#include <optional>
#include <stdint.h>

namespace HAL {

Prefs::Prefs()
{
}

Prefs::~Prefs()
{
}

uint8_t id = Prefs::ID_DEFAULT;

uint8_t Prefs::GetId()
{
    return id;
}

void Prefs::PutId(uint8_t val)
{
    id = val;
}

Prefs::KeyT key;

void Prefs::GetKey(KeyT &val)
{
    val = key;
}

void Prefs::PutKey(const KeyT &val)
{
    key = val;
}

Prefs::KeysT keys;

void Prefs::GetKnownKeys(KeysT &val)
{
    val = keys;
}

void Prefs::PutKnownKeys(const KeysT &val)
{
    keys = val;
}

uint16_t t_act_m = Prefs::T_ACT_M_DEFAULT;

uint16_t Prefs::GetTActM()
{
    return t_act_m;
}

void Prefs::PutTActM(uint16_t val)
{
    t_act_m = val;
}

uint16_t t_eco_m = Prefs::T_ECO_M_DEFAULT;

uint16_t Prefs::GetTEcoM()
{
    return t_eco_m;
}

void Prefs::PutTEcoM(uint16_t val)
{
    t_eco_m = val;
}

std::string Prefs::GetWifiSsid()
{
    return "";
}

void Prefs::PutWifiSsid(const std::string &val)
{
}

std::string Prefs::GetWifiPass()
{
    return "";
}

void Prefs::PutWifiPass(const std::string &val)
{
}

std::optional<uint32_t> prevTransition;

uint32_t Prefs::GetPrevTransition(uint32_t def)
{
    if (!prevTransition.has_value())
        return def;
    return *prevTransition;
}

void Prefs::PutPrevTransition(uint32_t val)
{
    prevTransition = val;
}

std::optional<uint8_t> prevMode;

uint8_t Prefs::GetPrevMode(uint8_t def)
{
    if (!prevMode.has_value())
        return def;
    return *prevMode;
}

void Prefs::PutPrevMode(uint8_t val)
{
    prevMode = val;
}

void Prefs::GetPrevTimes(uint8_t *val, size_t size)
{
}

void Prefs::PutPrevTimes(const uint8_t *val, size_t size)
{
}

uint32_t Prefs::GetRtcOffset(uint32_t def)
{
    return def;
}

void Prefs::PutRtcOffset(uint32_t val)
{
}

} //namespace HAL;
