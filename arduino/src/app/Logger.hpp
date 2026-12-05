#pragma once

#include <cstdint>
#include <string>

class Logger
{
    std::string buf;

public:
    Logger();

    void Clear();
    void Print();
    void Out(uint16_t num);
    void Out(const char *s);
    void Out(const uint8_t *data, uint8_t size);
};
