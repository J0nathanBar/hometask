#include "packets_generator/manager/packet_generator_manager.h"

#include "common/abstract/i_config.h"
#include "common/logger.h"

PacketGeneratorManager::PacketGeneratorManager(std::shared_ptr<IConfig> config,
                                               std::shared_ptr<IScheduler> scheduler)
    : m_config(config), m_scheduler(scheduler)
{
    // intentionally left blank
}

void PacketGeneratorManager::Initialize()
{
    std::size_t num_types = m_config->Size("packet_generator");
    LOG_INFO("PacketGeneratorManager: initializing {} packet generators", num_types);

    if (num_types == 0)
    {
        LOG_WARN("PacketGeneratorManager: no generator definitions found in config");
        return;
    }

    for (std::size_t i = 0; i < num_types; ++i)
    {
        LOG_INFO("PacketGeneratorManager: creating generator number {}", i + 1);
        auto generator = GeneratorFactory::Create(i, m_config, m_scheduler);
        m_generators.push_back(generator);
    }

    LOG_INFO("PacketGeneratorManager: initialized {} generators", m_generators.size());
}

void PacketGeneratorManager::Start()
{
    LOG_INFO("PacketGeneratorManager: starting {} generators", m_generators.size());
    for (auto& generator : m_generators)
    {
        generator->Start();
    }
    LOG_DEBUG("PacketGeneratorManager: start sequence completed");
}

void PacketGeneratorManager::Stop()
{
    LOG_INFO("PacketGeneratorManager: stopping {} generators", m_generators.size());
    for (auto& generator : m_generators)
    {
        generator->Stop();
    }
    LOG_DEBUG("PacketGeneratorManager: stop sequence completed");
}