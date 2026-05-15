#include "common/duplicate_filter.hpp"
#include "common/protocol.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    using namespace accel;

    std::string error;
    HelloMessage hello;
    assert(parse_hello(
            R"({"version":1,"type":"hello","role":"node_a","api_key":"secret"})",
            hello,
            error));
    assert(hello.role == ClientRole::NodeA);
    assert(hello.api_key == "secret");

    AccelPacket packet;
    assert(parse_accel(
            R"({"version":1,"type":"accel","timestamp":1712938123456,"x":0.1234,"y":9.807,"z":0.045})",
            packet,
            error));
    assert(packet.timestamp == 1712938123456);
    assert(std::abs(packet.x - 0.1234) < 0.000001);

    const std::string serialized = serialize_accel(packet);
    AccelPacket roundtrip;
    assert(parse_accel(serialized, roundtrip, error));
    assert(roundtrip.timestamp == packet.timestamp);
    assert(std::abs(roundtrip.y - packet.y) < 0.000001);

    DuplicateFilter filter(3);
    assert(filter.accept({kProtocolVersion, 1, 1.00049, 2.00049, 3.00049}));
    assert(!filter.accept({kProtocolVersion, 2, 1.00048, 2.00048, 3.00048}));
    assert(filter.accept({kProtocolVersion, 3, 1.002, 2.00048, 3.00048}));

    AccelModule module;
    assert(parse_module(
            R"({"version":1,"type":"module","timestamp":1712938123456,"module":9.808})",
            module,
            error));
    assert(std::abs(module.module - 9.808) < 0.000001);

    assert(!parse_accel(R"({"version":2,"type":"accel","timestamp":1,"x":1,"y":2,"z":3})",
                        packet,
                        error));

    std::cout << "protocol_tests passed\n";
    return 0;
}
