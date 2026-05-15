#pragma once

#include "common/protocol.hpp"

#include <optional>
#include <tuple>

namespace accel {

class DuplicateFilter {
public:
    explicit DuplicateFilter(int precision_digits);

    bool accept(const AccelPacket& packet);
    void reset();

private:
    using Signature = std::tuple<long long, long long, long long>;

    Signature signature_for(const AccelPacket& packet) const;

    int precision_digits_;
    std::optional<Signature> previous_;
};

} // namespace accel
