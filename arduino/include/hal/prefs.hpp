#pragma once

#include "aop/IMifare.hpp"
#include "aop/PunchCard.hpp"
#include <cstddef>
#include <cstdint>
#include <stdint.h>
#include <string>

namespace HAL {

class Prefs
{
public:
    Prefs();
    ~Prefs();

    Prefs(const Prefs &) = delete;
    Prefs& operator=(const Prefs &) = delete;

    static constexpr const uint8_t ID_DEFAULT = 1;
    uint8_t GetId();
    void PutId(uint8_t val);

    using KeyT = AOP::IMifare::KeyT;
    static constexpr const uint8_t KEY_SIZE = AOP::IMifare::KEY_SIZE;
    static constexpr const KeyT KEY_DEFAULT = AOP::IMifare::KEY_DEFAULT;
    void GetKey(KeyT &);
    void PutKey(const KeyT &);

    using KeysT = AOP::PunchCard::KeysT;
    void GetKnownKeys(KeysT &);
    void PutKnownKeys(const KeysT &);

    static constexpr const uint16_t T_ACT_M_DEFAULT = 10;
    uint16_t GetTActM();
    void PutTActM(uint16_t val);

    static constexpr const uint16_t T_ECO_M_DEFAULT = 3 * 60;
    uint16_t GetTEcoM();
    void PutTEcoM(uint16_t val);

    std::string GetWifiSsid();
    void PutWifiSsid(const std::string &);
    std::string GetWifiPass();
    void PutWifiPass(const std::string &);

    uint32_t GetPrevTransition(uint32_t def);
    void PutPrevTransition(uint32_t val);
    uint8_t GetPrevMode(uint8_t def);
    void PutPrevMode(uint8_t val);
    void GetPrevTimes(uint8_t *val, size_t size);
    void PutPrevTimes(const uint8_t *val, size_t size);

    uint32_t GetRtcOffset(uint32_t def);
    void PutRtcOffset(uint32_t val);
};

} //namespace HAL;
