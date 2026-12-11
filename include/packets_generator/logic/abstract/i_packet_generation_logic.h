#pragma once

#include <chrono>

class IPacketGenerationLogic
{
  public:
    virtual ~IPacketGenerationLogic() = default;
    virtual std::size_t GetPacketSize() = 0;
    virtual std::chrono::milliseconds GetNextPacketDelay() = 0;
};