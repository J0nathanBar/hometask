#include "components/scheduler/proportional_bound.h"
#include "mocks/recording_tunnel_manager.h"
#include "models/packet.h"
#include "scheduler/dynamic_target_bitrate_scheduler.h"
#include "target_bitrate_helper/abstract/i_target_bitrate_helper.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <gtest/gtest.h>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace
{
    const std::vector<std::uint64_t> TARGETS{2000, 4000, 8000, 16000};
    const std::vector<std::uint64_t> NEW_TARGETS{10000, 1000, 5000, 1000};
    constexpr std::size_t MAX_SIZE = 1200;
    constexpr std::chrono::milliseconds FAST_PERIOD{1};

    // Returns `first` on the first call and `later` on every call after it, and records the
    // calling thread. Thread-safe: the test thread reads while the dispatcher calls. The timeout
    // in WaitForCalls only turns a hang into a failure; tests never assert on timing.
    class ScriptedTargetHelper : public ITargetBitrateHelper
    {
      public:
        ScriptedTargetHelper(std::vector<std::uint64_t> first, std::vector<std::uint64_t> later)
            : m_first(std::move(first)), m_later(std::move(later))
        {
        }

        std::vector<std::uint64_t> GetTargetBitrateKbps() const override
        {
            std::size_t call_index = 0;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                call_index = m_call_threads.size();
                m_call_threads.push_back(std::this_thread::get_id());
            }
            m_cv.notify_all();
            return call_index == 0 ? m_first : m_later;
        }

        bool WaitForCalls(std::size_t count) const
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            return m_cv.wait_for(lock, std::chrono::seconds(5),
                                 [&] { return m_call_threads.size() >= count; });
        }

        std::vector<std::thread::id> CallThreads() const
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_call_threads;
        }

      private:
        std::vector<std::uint64_t> m_first;
        std::vector<std::uint64_t> m_later;
        mutable std::mutex m_mutex;
        mutable std::condition_variable m_cv;
        mutable std::vector<std::thread::id> m_call_threads;
    };
} // namespace

TEST(DynamicTargetBitrateSchedulerTest, InvalidArguments_Throw)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    auto helper = std::make_shared<ScriptedTargetHelper>(TARGETS, TARGETS);
    EXPECT_THROW(DynamicTargetBitrateScheduler(tunnels, nullptr), std::invalid_argument);
    EXPECT_THROW(DynamicTargetBitrateScheduler(nullptr, helper), std::invalid_argument);
    auto empty = std::make_shared<ScriptedTargetHelper>(std::vector<std::uint64_t>{}, TARGETS);
    EXPECT_THROW(DynamicTargetBitrateScheduler(tunnels, empty), std::invalid_argument);
}

TEST(DynamicTargetBitrateSchedulerTest, HelperRequeriedPeriodically_OnDispatcherThread)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    auto helper = std::make_shared<ScriptedTargetHelper>(TARGETS, TARGETS);
    DynamicTargetBitrateScheduler scheduler(tunnels, helper, FAST_PERIOD);

    scheduler.Start();
    ASSERT_TRUE(helper->WaitForCalls(4)); // constructor + 3 refreshes, with no traffic
    scheduler.Enqueue(std::make_shared<Packet>(0, 500));
    scheduler.Stop();

    const auto records = tunnels->Records();
    ASSERT_EQ(records.size(), 1U);
    const std::thread::id dispatcher = records[0].m_thread_id;
    const auto calls = helper->CallThreads();
    EXPECT_EQ(calls.front(), std::this_thread::get_id()); // the constructor's query
    for (std::size_t i = 1; i < calls.size(); ++i)
    {
        EXPECT_EQ(calls[i], dispatcher) << "call " << i;
    }
    EXPECT_EQ(scheduler.GetStats().m_refresh_failures, 0U);
}

TEST(DynamicTargetBitrateSchedulerTest, TargetChange_LaterPacketsFollowNewTargets)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    auto helper = std::make_shared<ScriptedTargetHelper>(TARGETS, NEW_TARGETS);
    DynamicTargetBitrateScheduler scheduler(tunnels, helper, FAST_PERIOD);

    scheduler.Start();
    // The dispatcher refreshes one call at a time, so once the third call has started the second
    // (the first to return NEW_TARGETS) has been applied. Later refreshes return the same
    // targets and keep the counters, so every packet below is split under NEW_TARGETS alone.
    ASSERT_TRUE(helper->WaitForCalls(3));
    for (std::uint64_t i = 0; i < 1700; ++i)
    {
        scheduler.Enqueue(std::make_shared<Packet>(i, 100 + (i * 7919U) % 1101));
    }
    scheduler.Stop();

    const auto records = tunnels->Records();
    ASSERT_EQ(records.size(), 1700U);
    std::vector<std::uint64_t> bytes(4, 0);
    for (std::size_t i = 0; i < records.size(); ++i)
    {
        bytes[records[i].m_tunnel_id] += records[i].m_packet->m_size_bytes;
        ASSERT_EQ(CheckProportionalBound(bytes, NEW_TARGETS, MAX_SIZE), "") << "after send " << i;
    }
    // Tunnel 0 now has the largest target (it had the smallest before).
    EXPECT_GT(bytes[0], bytes[2]);
    EXPECT_GT(bytes[2], bytes[1]);
}

TEST(DynamicTargetBitrateSchedulerTest, ConcurrentProducersWhileRefreshing_ExactlyOnceFromOneThread)
{
    constexpr int PRODUCER_COUNT = 8;
    constexpr int PACKETS_PER_PRODUCER = 2500;
    constexpr std::size_t TOTAL_PACKETS = PRODUCER_COUNT * PACKETS_PER_PRODUCER;

    auto tunnels = std::make_shared<RecordingTunnelManager>();
    auto helper = std::make_shared<ScriptedTargetHelper>(TARGETS, TARGETS);
    DynamicTargetBitrateScheduler scheduler(tunnels, helper, FAST_PERIOD);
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
    // Unchanged targets keep the counters across refreshes, so the Step 2 bound holds over the
    // whole run.
    std::set<const Packet*> sent;
    std::vector<std::uint64_t> bytes(TARGETS.size(), 0);
    for (std::size_t i = 0; i < records.size(); ++i)
    {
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
    EXPECT_EQ(stats.m_refresh_failures, 0U);
}

TEST(DynamicTargetBitrateSchedulerTest, BadRefreshResult_CountedOldTargetsKeptAllSent)
{
    // Every refresh returns 3 targets for 4 tunnels: Refresh throws, the dispatcher counts it and
    // the split keeps following the constructor's targets.
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    auto helper = std::make_shared<ScriptedTargetHelper>(
        TARGETS, std::vector<std::uint64_t>{1000, 1000, 1000});
    DynamicTargetBitrateScheduler scheduler(tunnels, helper, FAST_PERIOD);

    scheduler.Start();
    ASSERT_TRUE(helper->WaitForCalls(3));
    for (std::uint64_t i = 0; i < 1500; ++i)
    {
        scheduler.Enqueue(std::make_shared<Packet>(i, 100 + (i * 7919U) % 1101));
    }
    scheduler.Stop();

    const auto records = tunnels->Records();
    ASSERT_EQ(records.size(), 1500U);
    std::vector<std::uint64_t> bytes(4, 0);
    for (const auto& record : records)
    {
        bytes[record.m_tunnel_id] += record.m_packet->m_size_bytes;
    }
    EXPECT_EQ(CheckProportionalBound(bytes, TARGETS, MAX_SIZE), "");
    const DispatchStats stats = scheduler.GetStats();
    EXPECT_EQ(stats.m_sent, 1500U);
    EXPECT_EQ(stats.m_send_failures, 0U);
    EXPECT_GE(stats.m_refresh_failures, 2U); // every call after the constructor's failed
    EXPECT_EQ(stats.m_refresh_failures, helper->CallThreads().size() - 1);
}
