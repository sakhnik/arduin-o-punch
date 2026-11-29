#include "hal/mifare.hpp"

namespace HAL {

void Mifare::Setup()
{
}

bool Mifare::SelfCheck()
{
    return true;
}

AOP::IMifare* Mifare::Get()
{
    return nullptr;
}

void Mifare::Reset()
{

}

AOP::ErrorCode Mifare::DetectCard()
{
    return AOP::ErrorCode::NO_CARD;
}

void Mifare::StopCard()
{

}

} //namespace HAL;
