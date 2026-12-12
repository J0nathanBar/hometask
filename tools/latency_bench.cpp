// latency-bench: measures enqueue-to-send latency under the real pipeline.
//
// Runs what src/main.cpp runs (real generators from configs/default.yaml, RandomTargetBitrate,
// DynamicTargetBitrateScheduler, TunnelManager) with two wrappers:
// - TimestampingScheduler stamps each packet just before it is handed to the scheduler, so the
//   measurement includes the producer's wait on the queue lock;
// - TimingTunnelManager stamps it when SendPacket is entered, then forwards to TunnelManager.
// Latency = send stamp - enqueue stamp, per packet. Run from the repo root:
//   ./build/src/latency-bench [seconds]      (default 20)
//
// Measurement bias: LatencyRecorder's mutex adds a short critical section (a hash-map insert or
// erase, roughly 100 ns) to every Enqueue and every send.

#include "common/logger.h"
#include "common/yaml_config.h"
#include "models/packet.h"
#include "packets_generator/manager/packet_generator_manager.h"
#include "scheduler/abstract/i_scheduler.h"
#include "scheduler/dynamic_target_bitrate_scheduler.h"
#include "target_bitrate_helper/random_target_bitrate.h"
#include "tunnel_manager/abstract/i_tunnel_manager.h"
#include "tunnel_manager/tunnel_manager.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <numeric>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
    using Clock = std::chrono::steady_clock;

    // Enqueue time per in-flight packet, and the finished latencies. Thread-safe.
    // Keyed by pointer: a packet is alive from Enqueue until SendPacket returns, and its entry is
    // erased by then, so a recycled address can only belong to a later Enqueue.
    class LatencyRecorder
    {
      public:
        void MarkEnqueued(const Packet* packet, Clock::time_point when)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_in_flight[packet] = when;
            if (m_first_enqueue == Clock::time_point{})
            {
                m_first_enqueue = when;
            }
        }

        void MarkSent(const Packet* packet, Clock::time_point when)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            const auto it = m_in_flight.find(packet);
            if (it == m_in_flight.end())
            {
                ++m_unmatched;
                return;
            }
            m_latencies_ns.push_back(
                std::chrono::duration_cast<std::chrono::nanoseconds>(when - it->second).count());
            m_in_flight.erase(it);
            m_last_send = when;
        }

        // Only after the pipeline stopped.
        std::vector<std::int64_t> Latencies() const
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_latencies_ns;
        }

        std::uint64_t Unmatched() const
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_unmatched;
        }

        // First enqueue to last send, including the generators' shutdown (B7).
        double SpanSeconds() const
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            return std::chrono::duration<double>(m_last_send - m_first_enqueue).count();
        }

      private:
        mutable std::mutex m_mutex;
        std::unordered_map<const Packet*, Clock::time_point> m_in_flight;
        std::vector<std::int64_t> m_latencies_ns;
        std::uint64_t m_unmatched = 0;
        Clock::time_point m_first_enqueue{};
        Clock::time_point m_last_send{};
    };

    // IScheduler decorator: stamps first, then forwards, so no packet can be sent unstamped.
    class TimestampingScheduler : public IScheduler
    {
      public:
        TimestampingScheduler(std::shared_ptr<IScheduler> inner,
                              std::shared_ptr<LatencyRecorder> recorder)
            : m_inner(std::move(inner)), m_recorder(std::move(recorder))
        {
        }

        void Enqueue(std::shared_ptr<Packet> packet) override
        {
            m_recorder->MarkEnqueued(packet.get(), Clock::now());
            m_inner->Enqueue(std::move(packet));
        }

      private:
        std::shared_ptr<IScheduler> m_inner;
        std::shared_ptr<LatencyRecorder> m_recorder;
    };

    // Stamps on entry, then forwards to the real sink (its trace-log cost stays in the path).
    class TimingTunnelManager : public ITunnelManager
    {
      public:
        explicit TimingTunnelManager(std::shared_ptr<LatencyRecorder> recorder)
            : m_recorder(std::move(recorder))
        {
        }

        void SendPacket(std::uint64_t tunnel_id, std::shared_ptr<Packet> packet) override
        {
            m_recorder->MarkSent(packet.get(), Clock::now());
            m_sink.SendPacket(tunnel_id, std::move(packet));
        }

      private:
        std::shared_ptr<LatencyRecorder> m_recorder;
        TunnelManager m_sink;
    };

    double percentile_us(const std::vector<std::int64_t>& sorted_ns, double fraction)
    {
        const auto last = static_cast<double>(sorted_ns.size() - 1);
        const auto index = static_cast<std::size_t>(fraction * last + 0.5);
        return static_cast<double>(sorted_ns[index]) / 1000.0;
    }

    void print_latency(std::vector<std::int64_t> latencies_ns, double seconds)
    {
        if (latencies_ns.empty())
        {
            std::printf("no packets measured\n");
            return;
        }
        std::sort(latencies_ns.begin(), latencies_ns.end());
        const double sum_ns = std::accumulate(latencies_ns.begin(), latencies_ns.end(), 0.0);
        const auto count = static_cast<double>(latencies_ns.size());
        std::printf("packets measured %zu (%.0f pkt/s)\n", latencies_ns.size(), count / seconds);
        std::printf("latency us: mean %.1f  p50 %.1f  p90 %.1f  p99 %.1f  p99.9 %.1f  max %.1f\n",
                    sum_ns / count / 1000.0, percentile_us(latencies_ns, 0.50),
                    percentile_us(latencies_ns, 0.90), percentile_us(latencies_ns, 0.99),
                    percentile_us(latencies_ns, 0.999),
                    static_cast<double>(latencies_ns.back()) / 1000.0);
    }

    void print_stats(const DispatchStats& stats, std::uint64_t unmatched)
    {
        std::printf("enqueued %llu sent %llu send_failures %llu refresh_failures %llu "
                    "unmatched %llu\n",
                    static_cast<unsigned long long>(stats.m_enqueued),
                    static_cast<unsigned long long>(stats.m_sent),
                    static_cast<unsigned long long>(stats.m_send_failures),
                    static_cast<unsigned long long>(stats.m_refresh_failures),
                    static_cast<unsigned long long>(unmatched));
    }

    void apply_log_level(const std::shared_ptr<IConfig>& config)
    {
        try
        {
            Logger::SetLevelFromString(config->GetString("logging", "level"));
        }
        catch (...)
        {
            // keep the default level, as src/main.cpp does
        }
    }
} // namespace

int main(int argc, char** argv)
{
    const int seconds = argc > 1 ? std::max(1, std::atoi(argv[1])) : 20;
    Logger::Init();
    auto config = YamlConfig::LoadFromFile("configs/default.yaml");
    apply_log_level(config);

    auto recorder = std::make_shared<LatencyRecorder>();
    auto helper = std::make_shared<RandomTargetBitrate>();
    auto scheduler = std::make_shared<DynamicTargetBitrateScheduler>(
        std::make_shared<TimingTunnelManager>(recorder), helper);
    auto generators = std::make_shared<PacketGeneratorManager>(
        config, std::make_shared<TimestampingScheduler>(scheduler, recorder));

    scheduler->Start();
    generators->Initialize();
    generators->Start();
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    generators->Stop(); // producers first, then Stop() drains the queue
    scheduler->Stop();

    std::printf("seed %llu, %d s requested, %.1f s first enqueue to last send\n",
                static_cast<unsigned long long>(helper->Seed()), seconds, recorder->SpanSeconds());
    print_stats(scheduler->GetStats(), recorder->Unmatched());
    print_latency(recorder->Latencies(), recorder->SpanSeconds());
    return 0;
}
