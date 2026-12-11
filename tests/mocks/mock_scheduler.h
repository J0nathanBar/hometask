#pragma once

#include "models/packet.h"
#include "scheduler/abstract/i_scheduler.h"

#include <gmock/gmock.h>
#include <memory>

class MockScheduler : public IScheduler
{
  public:
    MOCK_METHOD(void, Enqueue, (std::shared_ptr<Packet> packet), (override));
};