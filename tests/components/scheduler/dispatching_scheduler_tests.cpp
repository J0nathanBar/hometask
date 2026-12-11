#include "mocks/mock_tunnel_manager.h"
#include "mocks/recording_tunnel_manager.h"
#include "models/packet.h"
#include "scheduler/abstract/i_tunnel_selector.h"
#include "scheduler/dispatching_scheduler.h"

#include <cstdint>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <memory>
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
