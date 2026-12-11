#pragma once

#include <cstdint>
#include <vector>

class ITargetBitrateHelper
{
  public:
    virtual ~ITargetBitrateHelper() = default;

    virtual std::vector<uint64_t> GetTargetBitrateKbps() const = 0;
};
