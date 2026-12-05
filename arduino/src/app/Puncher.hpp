#pragma once

#include "aop/ErrorCode.hpp"

class Settings;
class Operation;
class Buzzer;
class OutMux;

class Puncher
{
public:
    Puncher(Settings &, Operation &, Buzzer &, OutMux &);
    int Setup();
    AOP::ErrorCode Punch();

private:
    Settings &_settings;
    Operation &_operation;
    Buzzer &_buzzer;
    OutMux &_outMux;

    AOP::ErrorCode DoPunch();
    AOP::ErrorCode DoReadOut();
    AOP::ErrorCode DoFormat();
};
