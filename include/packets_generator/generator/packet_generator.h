#pragma once

#include "models/packet.h"
#include "packets_generator/generator/abstract/i_packet_generator.h"
#include "packets_generator/logic/abstract/i_packet_generation_logic.h"
#include "scheduler/abstract/i_scheduler.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

class PacketGenerator : public IPacketGenerator
{
  public:
    PacketGenerator(std::uint64_t id, std::shared_ptr<IScheduler> scheduler,
                    std::shared_ptr<IPacketGenerationLogic> logic,
                    std::uint64_t debug_print_frequency = 1000);

    ~PacketGenerator();

    void Start() override;
    void Stop() override;
    bool IsRunning() const override;

  private:
    void generate_loop();
    void enqueue_packet(std::shared_ptr<Packet> packet);

    std::uint64_t m_id;
    std::shared_ptr<IScheduler> m_scheduler;
    std::shared_ptr<IPacketGenerationLogic> m_logic;
    std::uint64_t m_debug_print_frequency;
    std::thread m_generator_thread;
    std::atomic<bool> m_kill_flag{false};
    std::atomic<bool> m_thread_running{false};
    std::uint64_t m_next_id{0};
};