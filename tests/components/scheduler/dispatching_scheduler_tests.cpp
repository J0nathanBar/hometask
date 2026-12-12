#include "mocks/mock_tunnel_manager.h"
#include "mocks/recording_tunnel_manager.h"
#include "models/packet.h"
#include "scheduler/abstract/i_tunnel_selector.h"
#include "scheduler/dispatching_scheduler.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

namespace
{

    // Sends packet with size s to tunnel (s % tunnel_count): lets tests choose the tunnel per
    // packet.
    class SizeModuloSelector : public ITunnelSelector
    {
      public:
        explicit SizeModuloSelector(std::size_t tunnel_count) : m_tunnel_count(tunnel_count) {}

        std::uint64_t SelectTunnel(const Packet& packet) override
        {
            return packet.m_size_bytes % m_tunnel_count;
        }

        std::size_t TunnelCount() const override
        {
            return m_tunnel_count;
        }

      private:
        std::size_t m_tunnel_count;
    };

    class FixedSelector : public ITunnelSelector
    {
      public:
        FixedSelector(std::uint64_t tunnel_id, std::size_t tunnel_count)
            : m_tunnel_id(tunnel_id), m_tunnel_count(tunnel_count)
        {
        }

        std::uint64_t SelectTunnel(const Packet& /*packet*/) override
        {
            return m_tunnel_id;
        }

        std::size_t TunnelCount() const override
        {
            return m_tunnel_count;
        }

      private:
        std::uint64_t m_tunnel_id;
        std::size_t m_tunnel_count;
    };

    // Sends everything to tunnel 0 and records each Refresh() call (thread id), optionally
    // throwing from it. Refresh runs on the dispatcher thread while the test reads, so the
    // record is guarded by a mutex. The timeout in WaitForRefreshes only turns a hang into a
    // failure; tests never assert on timing.
    class RefreshRecordingSelector : public ITunnelSelector
    {
      public:
        RefreshRecordingSelector(std::chrono::steady_clock::duration period, bool throw_on_refresh)
            : m_period(period), m_throw_on_refresh(throw_on_refresh)
        {
        }

        std::uint64_t SelectTunnel(const Packet& /*packet*/) override
        {
            return 0;
        }

        std::size_t TunnelCount() const override
        {
            return 1;
        }

        std::chrono::steady_clock::duration RefreshPeriod() const override
        {
            return m_period;
        }

        void Refresh() override
        {
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_refresh_threads.push_back(std::this_thread::get_id());
            }
            m_cv.notify_all();
            if (m_throw_on_refresh)
            {
                throw std::runtime_error("refresh failed");
            }
        }

        bool WaitForRefreshes(std::size_t count)
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            return m_cv.wait_for(lock, std::chrono::seconds(5),
                                 [&] { return m_refresh_threads.size() >= count; });
        }

        std::vector<std::thread::id> RefreshThreads() const
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_refresh_threads;
        }

      private:
        std::chrono::steady_clock::duration m_period;
        bool m_throw_on_refresh;
        mutable std::mutex m_mutex;
        std::condition_variable m_cv;
        std::vector<std::thread::id> m_refresh_threads;
    };

    std::shared_ptr<Packet> make_packet(std::uint64_t id, std::size_t size)
    {
        return std::make_shared<Packet>(id, size);
    }

} // namespace

TEST(DispatchingSchedulerTest, Constructor_InvalidArguments_Throws)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    EXPECT_THROW(DispatchingScheduler(nullptr, std::make_unique<SizeModuloSelector>(4)),
                 std::invalid_argument);
    EXPECT_THROW(DispatchingScheduler(tunnels, nullptr), std::invalid_argument);
    EXPECT_THROW(DispatchingScheduler(tunnels, std::make_unique<SizeModuloSelector>(0)),
                 std::invalid_argument);
}

TEST(DispatchingSchedulerTest, SinglePacket_SentToSelectedTunnelAndCounted)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    DispatchingScheduler scheduler(tunnels, std::make_unique<SizeModuloSelector>(4));
    scheduler.Start();
    auto packet = make_packet(7, 102); // 102 % 4 == 2
    scheduler.Enqueue(packet);
    scheduler.Stop();

    const auto records = tunnels->Records();
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].m_tunnel_id, 2U);
    EXPECT_EQ(records[0].m_packet, packet);

    const DispatchStats stats = scheduler.GetStats();
    EXPECT_EQ(stats.m_enqueued, 1U);
    EXPECT_EQ(stats.m_sent, 1U);
    EXPECT_EQ(stats.m_packets_per_tunnel, (std::vector<std::uint64_t>{0, 0, 1, 0}));
    EXPECT_EQ(stats.m_bytes_per_tunnel, (std::vector<std::uint64_t>{0, 0, 102, 0}));
}

TEST(DispatchingSchedulerTest, SingleProducer_PreservesFifoOrder)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    DispatchingScheduler scheduler(tunnels, std::make_unique<SizeModuloSelector>(4));
    std::vector<std::shared_ptr<Packet>> packets;
    for (std::uint64_t i = 0; i < 1000; ++i)
    {
        packets.push_back(make_packet(i, 100 + i));
    }

    scheduler.Start();
    for (const auto& packet : packets)
    {
        scheduler.Enqueue(packet);
    }
    scheduler.Stop();

    const auto records = tunnels->Records();
    ASSERT_EQ(records.size(), packets.size());
    for (std::size_t i = 0; i < packets.size(); ++i)
    {
        EXPECT_EQ(records[i].m_packet, packets[i]) << "at index " << i;
    }
}

TEST(DispatchingSchedulerTest, ConcurrentProducers_EveryPacketSentExactlyOnceFromOneThread)
{
    constexpr int PRODUCER_COUNT = 8;
    constexpr int PACKETS_PER_PRODUCER = 5000;

    auto tunnels = std::make_shared<RecordingTunnelManager>();
    DispatchingScheduler scheduler(tunnels, std::make_unique<SizeModuloSelector>(4));
    scheduler.Start();

    std::vector<std::thread> producers;
    std::vector<std::thread::id> producer_ids(PRODUCER_COUNT);
    std::vector<std::vector<std::shared_ptr<Packet>>> produced(PRODUCER_COUNT);
    for (int p = 0; p < PRODUCER_COUNT; ++p)
    {
        producers.emplace_back(
            [&, p]
            {
                producer_ids[p] = std::this_thread::get_id();
                for (int i = 0; i < PACKETS_PER_PRODUCER; ++i)
                {
                    // Packet ids repeat across producers on purpose, like the real generators.
                    auto packet = make_packet(static_cast<std::uint64_t>(i), 100);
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
    ASSERT_EQ(records.size(), static_cast<std::size_t>(PRODUCER_COUNT * PACKETS_PER_PRODUCER));

    std::set<const Packet*> sent;
    const std::thread::id dispatcher_id = records.front().m_thread_id;
    for (const auto& record : records)
    {
        EXPECT_TRUE(sent.insert(record.m_packet.get()).second) << "duplicate send";
        EXPECT_EQ(record.m_thread_id, dispatcher_id);
    }
    for (const auto& producer_packets : produced)
    {
        for (const auto& packet : producer_packets)
        {
            EXPECT_EQ(sent.count(packet.get()), 1U) << "lost packet";
        }
    }
    for (const auto& producer_id : producer_ids)
    {
        EXPECT_NE(dispatcher_id, producer_id);
    }
    EXPECT_NE(dispatcher_id, std::this_thread::get_id());

    const DispatchStats stats = scheduler.GetStats();
    EXPECT_EQ(stats.m_enqueued, records.size());
    EXPECT_EQ(stats.m_sent, records.size());
    EXPECT_EQ(stats.m_rejected, 0U);
}

TEST(DispatchingSchedulerTest, EnqueueBeforeStart_SentAfterStart)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    DispatchingScheduler scheduler(tunnels, std::make_unique<SizeModuloSelector>(4));
    for (std::uint64_t i = 0; i < 10; ++i)
    {
        scheduler.Enqueue(make_packet(i, 100));
    }
    scheduler.Start();
    scheduler.Stop();

    EXPECT_EQ(tunnels->Records().size(), 10U);
    EXPECT_EQ(scheduler.GetStats().m_sent, 10U);
}

TEST(DispatchingSchedulerTest, StopWithoutStart_DoesNotSendAndCountsUndelivered)
{
    auto tunnels = std::make_shared<testing::StrictMock<MockTunnelManager>>();
    DispatchingScheduler scheduler(tunnels, std::make_unique<SizeModuloSelector>(4));
    scheduler.Enqueue(make_packet(1, 100));
    scheduler.Enqueue(make_packet(2, 100));
    scheduler.Stop(); // StrictMock fails the test if SendPacket is called

    const DispatchStats stats = scheduler.GetStats();
    EXPECT_EQ(stats.m_enqueued, 2U);
    EXPECT_EQ(stats.m_undelivered, 2U);
    EXPECT_EQ(stats.m_sent, 0U);
}

TEST(DispatchingSchedulerTest, EnqueueAfterStop_RejectedAndNotSent)
{
    auto tunnels = std::make_shared<testing::StrictMock<MockTunnelManager>>();
    DispatchingScheduler scheduler(tunnels, std::make_unique<SizeModuloSelector>(4));
    scheduler.Start();
    scheduler.Stop();
    scheduler.Enqueue(make_packet(1, 100));

    const DispatchStats stats = scheduler.GetStats();
    EXPECT_EQ(stats.m_rejected, 1U);
    EXPECT_EQ(stats.m_enqueued, 0U);
}

TEST(DispatchingSchedulerTest, NullPacket_Rejected)
{
    auto tunnels = std::make_shared<testing::StrictMock<MockTunnelManager>>();
    DispatchingScheduler scheduler(tunnels, std::make_unique<SizeModuloSelector>(4));
    scheduler.Start();
    scheduler.Enqueue(nullptr);
    scheduler.Stop();

    EXPECT_EQ(scheduler.GetStats().m_rejected, 1U);
}

TEST(DispatchingSchedulerTest, Lifecycle_RepeatedAndMissingCallsAreSafe)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    {
        DispatchingScheduler never_started(tunnels, std::make_unique<SizeModuloSelector>(4));
    }
    {
        DispatchingScheduler started_not_stopped(tunnels, std::make_unique<SizeModuloSelector>(4));
        started_not_stopped.Start();
        started_not_stopped.Enqueue(make_packet(1, 100));
        // Destructor must stop, drain and join.
    }
    EXPECT_EQ(tunnels->Records().size(), 1U);

    DispatchingScheduler scheduler(tunnels, std::make_unique<SizeModuloSelector>(4));
    scheduler.Start();
    scheduler.Start(); // ignored
    scheduler.Stop();
    scheduler.Stop();  // no-op
    scheduler.Start(); // ignored after Stop
    EXPECT_EQ(scheduler.GetStats().m_sent, 0U);
}

TEST(DispatchingSchedulerTest, SendPacketThrows_CountedAndDispatchContinues)
{
    auto tunnels = std::make_shared<testing::NiceMock<MockTunnelManager>>();
    EXPECT_CALL(*tunnels, SendPacket(testing::_, testing::_))
        .WillOnce(testing::Throw(std::runtime_error("tunnel down")))
        .WillRepeatedly(testing::Return());

    DispatchingScheduler scheduler(tunnels, std::make_unique<SizeModuloSelector>(4));
    scheduler.Start();
    for (std::uint64_t i = 0; i < 5; ++i)
    {
        scheduler.Enqueue(make_packet(i, 100));
    }
    scheduler.Stop();

    const DispatchStats stats = scheduler.GetStats();
    EXPECT_EQ(stats.m_send_failures, 1U);
    EXPECT_EQ(stats.m_sent, 4U);
}

TEST(DispatchingSchedulerTest, SelectorReturnsInvalidTunnel_CountedAsFailure)
{
    auto tunnels = std::make_shared<testing::StrictMock<MockTunnelManager>>();
    DispatchingScheduler scheduler(tunnels, std::make_unique<FixedSelector>(4, 4));
    scheduler.Start();
    scheduler.Enqueue(make_packet(1, 100));
    scheduler.Stop();

    EXPECT_EQ(scheduler.GetStats().m_send_failures, 1U);
}

TEST(DispatchingSchedulerTest, Stop_WithPacketsStillQueued_SendsAllBeforeReturning)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    DispatchingScheduler scheduler(tunnels, std::make_unique<SizeModuloSelector>(4));
    tunnels->BlockSends();
    scheduler.Start();

    std::vector<std::shared_ptr<Packet>> expected;
    expected.push_back(make_packet(0, 100));
    scheduler.Enqueue(expected.back());
    ASSERT_TRUE(tunnels->WaitForSendStarted()); // dispatcher is now held inside SendPacket(P0)
    for (std::uint64_t i = 1; i < 10; ++i)
    {
        expected.push_back(make_packet(i, 100));
        scheduler.Enqueue(expected.back()); // guaranteed to stay queued: dispatcher is held
    }

    std::thread stopper([&scheduler] { scheduler.Stop(); });

    // Wait, without sleeping, until Stop() has set its flag. While the dispatcher is held, an
    // accepted packet stays alive in the queue; a rejected one is destroyed inside Enqueue. So
    // the first probe that is already expired when Enqueue returns proves Stop() is under way,
    // while the 9 packets above are still queued. Accepted probes must be delivered too.
    bool stop_observed = false;
    for (std::uint64_t i = 0; i < 10'000'000 && !stop_observed; ++i)
    {
        auto probe = make_packet(1000 + i, 100);
        std::weak_ptr<Packet> watcher = probe;
        scheduler.Enqueue(probe);
        probe.reset();
        if (auto alive = watcher.lock())
        {
            expected.push_back(alive);
            std::this_thread::yield();
        }
        else
        {
            stop_observed = true;
        }
    }
    ASSERT_TRUE(stop_observed);

    tunnels->ReleaseSends();
    stopper.join();

    const auto records = tunnels->Records();
    ASSERT_EQ(records.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i)
    {
        EXPECT_EQ(records[i].m_packet, expected[i]) << "at index " << i;
    }
    const DispatchStats stats = scheduler.GetStats();
    EXPECT_EQ(stats.m_sent, expected.size());
    EXPECT_EQ(stats.m_rejected, 1U);
    EXPECT_EQ(stats.m_undelivered, 0U);
}

TEST(DispatchingSchedulerTest, Enqueue_WhileSendBlocked_DoesNotBlockProducers)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    DispatchingScheduler scheduler(tunnels, std::make_unique<SizeModuloSelector>(4));
    tunnels->BlockSends();
    scheduler.Start();

    scheduler.Enqueue(make_packet(0, 100));
    ASSERT_TRUE(tunnels->WaitForSendStarted());

    // The dispatcher is stuck in a slow send. If Enqueue waited on it, this loop would hang.
    for (std::uint64_t i = 1; i <= 100; ++i)
    {
        scheduler.Enqueue(make_packet(i, 100));
    }
    EXPECT_TRUE(tunnels->Records().empty());

    tunnels->ReleaseSends();
    scheduler.Stop();
    EXPECT_EQ(tunnels->Records().size(), 101U);
    EXPECT_EQ(scheduler.GetStats().m_sent, 101U);
}

TEST(DispatchingSchedulerTest, Stop_ConcurrentWithProducers_NoLossNoDuplicates)
{
    constexpr int PRODUCER_COUNT = 4;
    constexpr int PACKETS_PER_PRODUCER = 20000;

    auto tunnels = std::make_shared<RecordingTunnelManager>();
    DispatchingScheduler scheduler(tunnels, std::make_unique<SizeModuloSelector>(4));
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
                    auto packet = make_packet(static_cast<std::uint64_t>(i), 100);
                    produced[p].push_back(packet);
                    scheduler.Enqueue(packet);
                }
            });
    }

    // Stop as soon as traffic is flowing, while producers are (most likely) still enqueuing.
    // Whatever the interleaving, the invariants below must hold.
    ASSERT_TRUE(tunnels->WaitForRecords(1));
    scheduler.Stop();
    for (auto& producer : producers)
    {
        producer.join();
    }

    const auto records = tunnels->Records();
    const DispatchStats stats = scheduler.GetStats();
    EXPECT_EQ(stats.m_sent, records.size());
    EXPECT_EQ(stats.m_enqueued, records.size()); // every accepted packet was sent
    EXPECT_EQ(stats.m_enqueued + stats.m_rejected,
              static_cast<std::uint64_t>(PRODUCER_COUNT * PACKETS_PER_PRODUCER));

    std::set<const Packet*> all_produced;
    for (const auto& producer_packets : produced)
    {
        for (const auto& packet : producer_packets)
        {
            all_produced.insert(packet.get());
        }
    }
    std::set<const Packet*> sent;
    for (const auto& record : records)
    {
        EXPECT_TRUE(sent.insert(record.m_packet.get()).second) << "duplicate send";
        EXPECT_EQ(all_produced.count(record.m_packet.get()), 1U) << "unknown packet sent";
    }
}

TEST(DispatchingSchedulerTest, PacketsSentWhileRunning_NotOnlyAtShutdown)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    DispatchingScheduler scheduler(tunnels, std::make_unique<SizeModuloSelector>(4));
    scheduler.Start();

    scheduler.Enqueue(make_packet(0, 100));
    EXPECT_TRUE(tunnels->WaitForRecords(1)); // delivered before Stop() is called

    scheduler.Stop();
    EXPECT_EQ(scheduler.GetStats().m_sent, 1U);
}

TEST(DispatchingSchedulerTest, PeriodicSelector_RefreshedOnDispatcherThread_EvenWithoutTraffic)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    auto selector = std::make_unique<RefreshRecordingSelector>(std::chrono::milliseconds(1), false);
    RefreshRecordingSelector* selector_view = selector.get(); // owned by the scheduler
    DispatchingScheduler scheduler(tunnels, std::move(selector));

    scheduler.Start();
    ASSERT_TRUE(selector_view->WaitForRefreshes(3)); // no packet enqueued yet
    scheduler.Enqueue(make_packet(1, 100));
    scheduler.Stop();

    const auto records = tunnels->Records();
    ASSERT_EQ(records.size(), 1U);
    const std::thread::id dispatcher = records[0].m_thread_id;
    EXPECT_NE(dispatcher, std::this_thread::get_id());
    for (const std::thread::id& refresh_thread : selector_view->RefreshThreads())
    {
        EXPECT_EQ(refresh_thread, dispatcher);
    }
    EXPECT_EQ(scheduler.GetStats().m_refresh_failures, 0U);
}

TEST(DispatchingSchedulerTest, ZeroRefreshPeriod_NeverRefreshed)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    auto selector = std::make_unique<RefreshRecordingSelector>(
        std::chrono::steady_clock::duration::zero(), false);
    RefreshRecordingSelector* selector_view = selector.get();
    DispatchingScheduler scheduler(tunnels, std::move(selector));

    scheduler.Start();
    for (std::uint64_t i = 0; i < 100; ++i)
    {
        scheduler.Enqueue(make_packet(i, 100));
    }
    scheduler.Stop();

    EXPECT_EQ(tunnels->Records().size(), 100U);
    EXPECT_TRUE(selector_view->RefreshThreads().empty());
}

TEST(DispatchingSchedulerTest, RefreshThrows_CountedAndDispatchContinues)
{
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    auto selector = std::make_unique<RefreshRecordingSelector>(std::chrono::milliseconds(1), true);
    RefreshRecordingSelector* selector_view = selector.get();
    DispatchingScheduler scheduler(tunnels, std::move(selector));

    scheduler.Start();
    ASSERT_TRUE(selector_view->WaitForRefreshes(2));
    for (std::uint64_t i = 0; i < 10; ++i)
    {
        scheduler.Enqueue(make_packet(i, 100));
    }
    scheduler.Stop();

    const DispatchStats stats = scheduler.GetStats();
    EXPECT_EQ(stats.m_sent, 10U);
    EXPECT_EQ(stats.m_send_failures, 0U);
    EXPECT_EQ(stats.m_refresh_failures, selector_view->RefreshThreads().size());
    EXPECT_GE(stats.m_refresh_failures, 2U);
}

TEST(DispatchingSchedulerTest, LongRefreshPeriod_NotRefreshedPerBatch)
{
    // Deterministic guard against refreshing on every batch or spinning: with a one hour period
    // no deadline passes during the test, so Refresh must never run however many batches go by.
    auto tunnels = std::make_shared<RecordingTunnelManager>();
    auto selector = std::make_unique<RefreshRecordingSelector>(std::chrono::hours(1), false);
    RefreshRecordingSelector* selector_view = selector.get();
    DispatchingScheduler scheduler(tunnels, std::move(selector));

    scheduler.Start();
    for (std::uint64_t i = 0; i < 200; ++i)
    {
        scheduler.Enqueue(make_packet(i, 100));
        if (i % 20 == 0)
        {
            ASSERT_TRUE(tunnels->WaitForRecords(i + 1)); // force separate batches
        }
    }
    scheduler.Stop();

    EXPECT_EQ(tunnels->Records().size(), 200U);
    EXPECT_TRUE(selector_view->RefreshThreads().empty());
}
