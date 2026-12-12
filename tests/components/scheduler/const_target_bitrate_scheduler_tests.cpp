#include "components/scheduler/proportional_bound.h"
#include "mocks/mock_target_bitrate_helper.h"
#include "mocks/recording_tunnel_manager.h"
#include "models/packet.h"
#include "scheduler/const_target_bitrate_scheduler.h"

#include <cstddef>
#include <cstdint>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

using ::testing::Return;

namespace
{
    const std::vector<std::uint64_t> TARGETS{2000, 4000, 8000, 16000};
    constexpr std::size_t MAX_SIZE = 1200;

    std::shared_ptr<MockTargetBitrateHelper> make_helper(const std::vector<std::uint64_t>& targets)
    {
        auto helper = std::make_shared<MockTargetBitrateHelper>();
        EXPECT_CALL(*helper, GetTargetBitrateKbps()).Times(1).WillOnce(Return(targets));
        return helper;
    }
} // namespace

TEST(ConstTargetBitrateSchedulerTest, NullHelper_Throws)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    EXPECT_THROW(ConstTargetBitrateScheduler(tunnels, nullptr), std::invalid_argument);
}

TEST(ConstTargetBitrateSchedulerTest, NullTunnelManager_Throws)
{
    auto helper = make_helper(TARGETS);
    EXPECT_THROW(ConstTargetBitrateScheduler(nullptr, helper), std::invalid_argument);
}

TEST(ConstTargetBitrateSchedulerTest, EmptyTargets_Throws)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    auto helper = make_helper({});
    EXPECT_THROW(ConstTargetBitrateScheduler(tunnels, helper), std::invalid_argument);
}

TEST(ConstTargetBitrateSchedulerTest, HelperQueriedOnce_SplitFollowsTargets)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    auto helper = make_helper(TARGETS); // Times(1): no further queries while sending
    ConstTargetBitrateScheduler scheduler(tunnels, helper);

    scheduler.Start();
    for (std::uint64_t i = 0; i < 15 * 40; ++i)
    {
        scheduler.Enqueue(std::make_shared<Packet>(i, 1000));
    }
    scheduler.Stop();

    const DispatchStats stats = scheduler.GetStats();
    EXPECT_EQ(stats.m_sent, 600U);
    EXPECT_EQ(stats.m_packets_per_tunnel, (std::vector<std::uint64_t>{40, 80, 160, 320}));
}

TEST(ConstTargetBitrateSchedulerTest, ConcurrentProducers_ExactlyOnceAndProportional)
{
    constexpr int PRODUCER_COUNT = 8;
    constexpr int PACKETS_PER_PRODUCER = 2500;
    constexpr std::size_t TOTAL_PACKETS = PRODUCER_COUNT * PACKETS_PER_PRODUCER;

    auto tunnels = std::make_shared<RecordingTunnelManager>();
    ConstTargetBitrateScheduler scheduler(tunnels, make_helper(TARGETS));
    scheduler.Start();

    std::vector<std::vector<std::shared_ptr<Packet>>> produced(PRODUCER_COUNT);
    std::mutex producer_ids_mutex;
    std::set<std::thread::id> producer_ids;
    std::vector<std::thread> producers;
    for (int p = 0; p < PRODUCER_COUNT; ++p)
    {
        producers.emplace_back(
            [&, p]
            {
                {
                    std::lock_guard<std::mutex> lock(producer_ids_mutex);
                    producer_ids.insert(std::this_thread::get_id());
                }
                for (int i = 0; i < PACKETS_PER_PRODUCER; ++i)
                {
                    // Sizes 100..1200, different per producer.
                    const std::size_t size =
                        100 + (static_cast<std::size_t>(i * 7919 + p * 104729) % 1101);
                    auto packet = std::make_shared<Packet>(static_cast<std::uint64_t>(i), size);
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

    // The bound holds over the dispatch order, whatever the interleaving of producers.
    std::set<const Packet*> sent;
    std::vector<std::uint64_t> bytes(TARGETS.size(), 0);
    for (std::size_t i = 0; i < records.size(); ++i)
    {
        ASSERT_LT(records[i].m_tunnel_id, TARGETS.size());
        EXPECT_EQ(records[i].m_thread_id, records.front().m_thread_id);
        EXPECT_TRUE(sent.insert(records[i].m_packet.get()).second) << "duplicate send";
        bytes[records[i].m_tunnel_id] += records[i].m_packet->m_size_bytes;
        ASSERT_EQ(CheckProportionalBound(bytes, TARGETS, MAX_SIZE), "") << "after send " << i;
    }
    EXPECT_EQ(producer_ids.count(records.front().m_thread_id), 0U)
        << "SendPacket ran on a producer thread";
    for (const auto& producer_packets : produced)
    {
        for (const auto& packet : producer_packets)
        {
            EXPECT_EQ(sent.count(packet.get()), 1U) << "lost packet";
        }
    }

    const DispatchStats stats = scheduler.GetStats();
    EXPECT_EQ(stats.m_sent, TOTAL_PACKETS);
    EXPECT_EQ(stats.m_bytes_per_tunnel, bytes);
}
