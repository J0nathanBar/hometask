#pragma once

#include <memory>

class IConfig;
class IScheduler;
class PacketGenerator;

class GeneratorFactory
{
  public:
    static std::shared_ptr<PacketGenerator> Create(std::size_t index,
                                                   const std::shared_ptr<IConfig>& config,
                                                   const std::shared_ptr<IScheduler>& scheduler);
};