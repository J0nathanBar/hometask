#include "mocks/recording_tunnel_manager.h"
#include "models/packet.h"
#include "scheduler/round_robin_scheduler.h"

#include <cstdint>
#include <gtest/gtest.h>
#include <memory>
#include <set>
#include <thread>
#include <vector>

TEST(RoundRobinSchedulerTest, SingleProducer_TunnelsCycleInEnqueueOrder)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    RoundRobinScheduler scheduler(tunnels);
    std::vector<std::shared_ptr<Packet>> packets;
    for (std::uint64_t i = 0; i < 1001; ++i)
    {
        packets.push_back(std::make_shared<Packet>(i, 100 + (i % 1100)));
    }

    scheduler.Start();
    for (const auto& packet : packets)
    {
        scheduler.Enqueue(packet);
    }
    scheduler.Stop();

    const auto records = tunnels->Records();
    ASSERT_EQ(records.size(), packets.size());
    for (std::size_t i = 0; i < records.size(); ++i)
    {
        EXPECT_EQ(records[i].m_packet, packets[i]) << "at index " << i;
        EXPECT_EQ(records[i].m_tunnel_id, i % 4) << "at index " << i;
    }

    // 1001 = 4 * 250 + 1: tunnel 0 gets one extra packet.
    const DispatchStats stats = scheduler.GetStats();
    EXPECT_EQ(stats.m_packets_per_tunnel, (std::vector<std::uint64_t>{251, 250, 250, 250}));
}

TEST(RoundRobinSchedulerTest, ConcurrentProducers_BalancedAndExactlyOnce)
{
    constexpr int PRODUCER_COUNT = 8;
    constexpr int PACKETS_PER_PRODUCER = 2500;
    constexpr std::size_t TOTAL_PACKETS = PRODUCER_COUNT * PACKETS_PER_PRODUCER;

    auto tunnels = std::make_shared<RecordingTunnelManager>();
    RoundRobinScheduler scheduler(tunnels);
    scheduler.Start();

    std::vector<std::vector<std::shared_ptr<Packet>>> produced(PRODUCER_COUNT);
    std::vector<std::thread> producers;
    for (int p = 0; p < PRODUCER_COUNT; ++p)
    {
        producers.emplace_back(
            [&, p]
            {
                for (int i = 0; i < PACKETS_PER_PRODUCER; ++i)
                {
                    auto packet = std::make_shared<Packet>(static_cast<std::uint64_t>(i), 500);
                    produced[p].push_back(packet);
                    scheduler.Enqueue(packet);
                }
            });
    }
    for (auto& producer : producers)
    {
        producer.join();
    }
    scheduler.Stop();

    const auto records = tunnels->Records();
    ASSERT_EQ(records.size(), TOTAL_PACKETS);

    // Round robin holds over the global dispatch order, whatever the interleaving of producers.
    std::set<const Packet*> sent;
    for (std::size_t i = 0; i < records.size(); ++i)
    {
        EXPECT_EQ(records[i].m_tunnel_id, i % 4);
        EXPECT_EQ(records[i].m_thread_id, records.front().m_thread_id);
        EXPECT_TRUE(sent.insert(records[i].m_packet.get()).second) << "duplicate send";
    }
    for (const auto& producer_packets : produced)
    {
        for (const auto& packet : producer_packets)
        {
            EXPECT_EQ(sent.count(packet.get()), 1U) << "lost packet";
        }
    }

    const DispatchStats stats = scheduler.GetStats();
    EXPECT_EQ(stats.m_packets_per_tunnel, (std::vector<std::uint64_t>(4, TOTAL_PACKETS / 4)));
}

TEST(RoundRobinSchedulerTest, CustomTunnelCount)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    RoundRobinScheduler scheduler(tunnels, 3);
    scheduler.Start();
    for (std::uint64_t i = 0; i < 6; ++i)
    {
        scheduler.Enqueue(std::make_shared<Packet>(i, 100));
    }
    scheduler.Stop();

    EXPECT_EQ(scheduler.GetStats().m_packets_per_tunnel, (std::vector<std::uint64_t>{2, 2, 2}));
}
