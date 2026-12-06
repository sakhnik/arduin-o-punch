#include "hal/prefs.hpp"

namespace HAL {

Prefs::Prefs()
{
}

Prefs::~Prefs()
{
}

uint8_t Prefs::GetId()
{
    return ID_DEFAULT;
}

void Prefs::PutId(uint8_t val)
{
}

void Prefs::GetKey(KeyT &key)
{
}

void Prefs::PutKey(const KeyT &key)
{
}

void Prefs::GetKnownKeys(KeysT &keys)
{
}

void Prefs::PutKnownKeys(const KeysT &keys)
{
}

uint16_t Prefs::GetTActM()
{
    return T_ACT_M_DEFAULT;
}

void Prefs::PutTActM(uint16_t val)
{
}

uint16_t Prefs::GetTEcoM()
{
    return T_ECO_M_DEFAULT;
}

void Prefs::PutTEcoM(uint16_t val)
{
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

uint32_t Prefs::GetPrevTransition(uint32_t def)
{
    return def;
}

void Prefs::PutPrevTransition(uint32_t val)
{
}

uint8_t Prefs::GetPrevMode(uint8_t def)
{
    return def;
}

void Prefs::PutPrevMode(uint8_t val)
{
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
