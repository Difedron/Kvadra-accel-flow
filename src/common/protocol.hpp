#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace accel {

constexpr int kProtocolVersion = 1;

enum class ClientRole {
    NodeA,
    NodeB
};

struct HelloMessage {
    int version = kProtocolVersion;
    ClientRole role = ClientRole::NodeA;
    std::string api_key;
};

struct AccelPacket {
    int version = kProtocolVersion;
    int64_t timestamp = 0;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct AccelModule {
    int version = kProtocolVersion;
    int64_t timestamp = 0;
    double module = 0.0;
};

std::string role_to_string(ClientRole role);
std::optional<ClientRole> parse_role(const std::string& value);

std::string serialize_hello(const HelloMessage& message);
std::string serialize_accel(const AccelPacket& packet);
std::string serialize_module(const AccelModule& module);

bool parse_hello(const std::string& line, HelloMessage& message, std::string& error);
bool parse_accel(const std::string& line, AccelPacket& packet, std::string& error);
bool parse_module(const std::string& line, AccelModule& module, std::string& error);

int64_t unix_time_ms();
std::string with_newline(std::string line);

} // namespace accel
