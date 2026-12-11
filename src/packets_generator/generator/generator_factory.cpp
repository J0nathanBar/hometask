#include "packets_generator/generator/generator_factory.h"

#include "common/abstract/i_config.h"
#include "common/logger.h"
#include "packets_generator/generator/packet_generator.h"
#include "packets_generator/logic/random_packet_generation_logic.h"
#include "scheduler/abstract/i_scheduler.h"

#include <memory>
#include <string>

std::shared_ptr<PacketGenerator>
GeneratorFactory::Create(std::size_t index, const std::shared_ptr<IConfig>& config,
                         const std::shared_ptr<IScheduler>& scheduler)
{
    LOG_TRACE("GeneratorFactory: creating generator at index {}", index);

    std::string type;
    try
    {
        type = config->GetString("packet_generator", std::to_string(index), "type");
    }
    catch (const std::exception& ex)
    {
        LOG_ERROR("GeneratorFactory: failed reading type for index {}: {}", index, ex.what());
        throw;
    }
    const std::uint64_t id = static_cast<std::uint64_t>(index);

    LOG_TRACE("GeneratorFactory: index {} -> type='{}'", index, type);

    std::shared_ptr<IPacketGenerationLogic> logic;
    if (type == "random")
    {
        const double rate_mean =
            config->GetDouble("packet_generator", std::to_string(index), "var", "rate_mean");
        const double rate_std =
            config->GetDouble("packet_generator", std::to_string(index), "var", "rate_std");
        const double size_mean =
            config->GetDouble("packet_generator", std::to_string(index), "var", "size_mean");
        const double size_std =
            config->GetDouble("packet_generator", std::to_string(index), "var", "size_std");
        const std::size_t min_size =
            config->GetSizeT("packet_generator", std::to_string(index), "var", "min_size");
        const std::size_t max_size =
            config->GetSizeT("packet_generator", std::to_string(index), "var", "max_size");

        LOG_TRACE(
            "GeneratorFactory: random params index {} -> rate_mean={} rate_std={} size_mean={} "
            "size_std={} min_size={} max_size={}",
            index, rate_mean, rate_std, size_mean, size_std, min_size, max_size);

        logic = std::make_shared<RandomPacketGenerationLogic>(rate_mean, rate_std, size_mean,
                                                              size_std, min_size, max_size);
    }
    else
    {
        LOG_WARN("GeneratorFactory: unsupported generator type '{}' at index {} - skipping logic",
                 type, index);
    }

    // Read debug print frequency from config, default to 1000 if not specified
    std::uint64_t debug_print_frequency = 1000;
    try
    {
        debug_print_frequency = config->GetSizeT("logging", "debug_print_frequency");
    }
    catch (const std::exception&)
    {
        // Use default value if not specified
        LOG_DEBUG("GeneratorFactory: debug_print_frequency not specified, using default: {}",
                  debug_print_frequency);
    }

    auto generator = std::make_shared<PacketGenerator>(id, scheduler, logic, debug_print_frequency);
    LOG_TRACE("GeneratorFactory: created generator id={} type='{}'", id, type);
    return generator;
}