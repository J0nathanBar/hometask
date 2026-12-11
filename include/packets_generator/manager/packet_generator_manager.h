#pragma once

#include "packets_generator/generator/generator_factory.h"
#include "packets_generator/generator/packet_generator.h"
#include "packets_generator/manager/abstract/i_packet_generator_manager.h"

#include <memory>
#include <vector>

class PacketGeneratorManager : public IPacketGeneratorManager
{
  public:
    explicit PacketGeneratorManager(std::shared_ptr<IConfig> config,
                                    std::shared_ptr<IScheduler> scheduler);

    void Initialize() override;
    void Start() override;
    void Stop() override;

  private:
    std::shared_ptr<IConfig> m_config;
    std::shared_ptr<IScheduler> m_scheduler;
    std::vector<std::shared_ptr<IPacketGenerator>> m_generators;
};