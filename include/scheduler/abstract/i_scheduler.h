#pragma once

#include "models/packet.h"

#include <memory>

class IScheduler
{
  public:
    virtual ~IScheduler() = default;
    virtual void Enqueue(std::shared_ptr<Packet> packet) = 0;
};