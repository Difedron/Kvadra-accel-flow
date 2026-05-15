#include "common/duplicate_filter.hpp"

#include <cmath>
#include <stdexcept>

namespace accel {

DuplicateFilter::DuplicateFilter(int precision_digits)
    : precision_digits_(precision_digits) {
    if (precision_digits < 0 || precision_digits > 9) {
        throw std::invalid_argument("duplicate precision must be in range 0..9");
    }
}

bool DuplicateFilter::accept(const AccelPacket& packet) {
    const Signature current = signature_for(packet);
    if (previous_ && *previous_ == current) {
        return false;
    }

    previous_ = current;
    return true;
}

void DuplicateFilter::reset() {
    previous_.reset();
}

DuplicateFilter::Signature DuplicateFilter::signature_for(const AccelPacket& packet) const {
    const double scale = std::pow(10.0, precision_digits_);
    // В сигнатуру входят только значения датчика. Новая метка времени не делает
    // повторившееся физическое измерение полезным для дальнейшей обработки.
    return {
            static_cast<long long>(std::llround(packet.x * scale)),
            static_cast<long long>(std::llround(packet.y * scale)),
            static_cast<long long>(std::llround(packet.z * scale))};
}

} // namespace accel
