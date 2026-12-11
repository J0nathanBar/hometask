#pragma once

#include <cstddef>
#include <cstdint>

class Packet
{
  public:
    Packet(std::uint64_t id, std::size_t size_bytes);

    std::uint64_t m_id;
    std::size_t m_size_bytes;
};