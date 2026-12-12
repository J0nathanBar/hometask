#include "common/logger.h"
#include "common/yaml_config.h"
#include "packets_generator/manager/packet_generator_manager.h"
#include "scheduler/dynamic_target_bitrate_scheduler.h"
#include "target_bitrate_helper/random_target_bitrate.h"
#include "tunnel_manager/tunnel_manager.h"

#include <chrono>
#include <iostream>
#include <thread>

int main()
{
    Logger::Init();

    auto config = YamlConfig::LoadFromFile("configs/default.yaml");
    try
    {
        auto level = config->GetString("logging", "level");
        Logger::SetLevelFromString(level);
        LOG_INFO("Applied logging level from config: {}", level);
    }
    catch (...)
    {
        // ignore if not present; keep default level
    }

    LOG_INFO("Starting packet generation simulation");

    auto tunnel_manager = std::make_shared<TunnelManager>();
    auto target_helper = std::make_shared<RandomTargetBitrate>();
    LOG_INFO("RandomTargetBitrate seed {} (pass it to the constructor to replay this run)",
             target_helper->Seed());
    auto scheduler = std::make_shared<DynamicTargetBitrateScheduler>(tunnel_manager, target_helper);
    scheduler->Start();

    auto packet_manager = std::make_shared<PacketGeneratorManager>(config, scheduler);
    packet_manager->Initialize();

    int simulation_time = 10;
    try
    {
        simulation_time = static_cast<int>(config->GetInt64("global", "simulation_time"));
    }
    catch (...)
    {
        LOG_INFO("Simulation time not specified in config, using default: {} seconds",
                 simulation_time);
    }

    LOG_INFO("Starting packet generation for {} seconds", simulation_time);
    packet_manager->Start();

    for (int i = 1; i <= simulation_time; ++i)
    {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        LOG_INFO("Simulation progress: {} seconds elapsed", i);
    }

    // Producers first, so nothing is enqueued after the scheduler stops; Stop() then drains.
    packet_manager->Stop();
    scheduler->Stop();
    LOG_INFO("Packet generation simulation ended");

    return 0;
}