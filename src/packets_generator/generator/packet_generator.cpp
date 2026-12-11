#include "packets_generator/generator/packet_generator.h"

#include "common/logger.h"
#include "models/packet.h"
#include "packets_generator/logic/abstract/i_packet_generation_logic.h"
#include "scheduler/abstract/i_scheduler.h"

#include <chrono>
#include <thread>

PacketGenerator::PacketGenerator(std::uint64_t id, std::shared_ptr<IScheduler> scheduler,
                                 std::shared_ptr<IPacketGenerationLogic> logic,
                                 std::uint64_t debug_print_frequency)
    : m_id(id), m_scheduler(std::move(scheduler)), m_logic(std::move(logic)),
      m_debug_print_frequency(debug_print_frequency), m_kill_flag(false), m_thread_running(false),
      m_next_id(0)
{
    // intentionally left blank
}

PacketGenerator::~PacketGenerator()
{
    Stop();
}

void PacketGenerator::Start()
{
    if (m_thread_running.exchange(true))
    {
        LOG_WARN("[gen:{}] Generator already running", m_id);
        return;
    }

    m_kill_flag = false;
    m_generator_thread = std::thread(&PacketGenerator::generate_loop, this);
    LOG_INFO("[gen:{}] Packet generator started", m_id);
}

void PacketGenerator::Stop()
{
    if (!m_thread_running.exchange(false))
    {
        LOG_INFO("[gen:{}] Generator is not running", m_id);
        return;
    }

    m_kill_flag = true;
    if (m_generator_thread.joinable())
    {
        m_generator_thread.join();
        LOG_INFO("[gen:{}] Packet generator stopped", m_id);
    }
}

bool PacketGenerator::IsRunning() const
{
    return m_thread_running;
}

void PacketGenerator::enqueue_packet(std::shared_ptr<Packet> packet)
{
    if (!m_scheduler)
    {
        LOG_ERROR("[gen:{}] No scheduler available for packet enqueue", m_id);
        return;
    }

    m_scheduler->Enqueue(packet);
}

void PacketGenerator::generate_loop()
{
    LOG_DEBUG("[gen:{}] Packet generation loop started", m_id);

    std::uint64_t packet_count = 0;
    while (!m_kill_flag)
    {
        auto packet = std::make_shared<Packet>(m_next_id++, m_logic->GetPacketSize());
        LOG_TRACE("[gen:{}] Generated packet {} size {}", m_id, packet->m_id, packet->m_size_bytes);
        enqueue_packet(packet);

        packet_count++;
        if (packet_count % m_debug_print_frequency == 0)
        {
            LOG_DEBUG("[gen:{}] Generated {} packets", m_id, packet_count);
        }

        auto delay = m_logic->GetNextPacketDelay();
        std::this_thread::sleep_for(delay);
    }

    LOG_DEBUG("[gen:{}] Packet generation loop stopped", m_id);
}