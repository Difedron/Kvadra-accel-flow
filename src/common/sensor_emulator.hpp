#pragma once

#include "common/protocol.hpp"

#include <cstddef>
#include <optional>

namespace accel {

class SensorEmulator {
public:
    SensorEmulator(double frequency_hz, int duplicate_every);

    AccelPacket next_packet();

private:
    double frequency_hz_;
    int duplicate_every_;
    std::size_t index_ = 0;
    std::optional<AccelPacket> previous_;
};

} // namespace accel
