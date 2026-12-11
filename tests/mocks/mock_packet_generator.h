#pragma once

#include "packets_generator/generator/abstract/i_packet_generator.h"

#include <gmock/gmock.h>

class MockPacketGenerator : public IPacketGenerator
{
  public:
    MOCK_METHOD(void, Start, (), (override));
    MOCK_METHOD(void, Stop, (), (override));
    MOCK_METHOD(bool, IsRunning, (), (const, override));
};