#pragma once

#include <memory>

class IConfig;
class IScheduler;

class IPacketGeneratorManager
{
  public:
    virtual ~IPacketGeneratorManager() = default;

    virtual void Initialize() = 0;
    virtual void Start() = 0;
    virtual void Stop() = 0;
};