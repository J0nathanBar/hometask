#pragma once

#include "packets_generator/logic/abstract/i_packet_generation_logic.h"

#include <chrono>
#include <gmock/gmock.h>

class MockPacketGenerationLogic : public IPacketGenerationLogic
{
  public:
    MOCK_METHOD(std::size_t, GetPacketSize, (), (override));
    MOCK_METHOD(std::chrono::milliseconds, GetNextPacketDelay, (), (override));
};