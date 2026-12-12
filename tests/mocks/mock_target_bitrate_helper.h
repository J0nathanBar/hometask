#pragma once

#include "target_bitrate_helper/abstract/i_target_bitrate_helper.h"

#include <cstdint>
#include <gmock/gmock.h>
#include <vector>

class MockTargetBitrateHelper : public ITargetBitrateHelper
{
  public:
    MOCK_METHOD(std::vector<uint64_t>, GetTargetBitrateKbps, (), (const, override));
};
