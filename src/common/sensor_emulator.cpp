#include "common/sensor_emulator.hpp"

#include <cmath>

namespace accel {
namespace {

constexpr double kPi = 3.14159265358979323846;

} // namespace

SensorEmulator::SensorEmulator(double frequency_hz, int duplicate_every)
    : frequency_hz_(frequency_hz),
      duplicate_every_(duplicate_every) {}

AccelPacket SensorEmulator::next_packet() {
    if (duplicate_every_ > 0 && previous_ && index_ % duplicate_every_ == 0) {
        // Метка времени обновляется специально: так проверяется, что сервер
        // фильтрует повтор по x/y/z, а не по timestamp.
        AccelPacket duplicate = *previous_;
        duplicate.timestamp = unix_time_ms();
        ++index_;
        return duplicate;
    }

    const double t = static_cast<double>(index_) / frequency_hz_;
    AccelPacket packet;
    packet.timestamp = unix_time_ms();
    // Сигнал похож на спокойное движение устройства: базовая гравитация по Y
    // и небольшие синусоидальные отклонения по трем осям.
    packet.x = 0.65 * std::sin(2.0 * kPi * 0.7 * t);
    packet.y = 9.81 + 0.18 * std::cos(2.0 * kPi * 0.35 * t);
    packet.z = 0.32 * std::sin(2.0 * kPi * 1.1 * t + 0.4);

    previous_ = packet;
    ++index_;
    return packet;
}

} // namespace accel
