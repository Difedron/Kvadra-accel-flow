#include "common/config.hpp"
#include "common/logger.hpp"
#include "common/protocol.hpp"
#include "common/socket.hpp"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

namespace {

using namespace accel;

constexpr const char* kComponent = "node_b";

struct NodeBConfig {
    std::string host = "127.0.0.1";
    uint16_t port = 5050;
    std::string api_key = "local-demo-secret-change-me";
    int reconnect_ms = 1000;
    int64_t max_packets = 0;
};

class NodeBService {
public:
    explicit NodeBService(NodeBConfig config)
        : config_(std::move(config)) {}

    int run() {
        // Узел B не хранит состояние между подключениями. После обрыва достаточно
        // открыть новый TCP-сеанс и продолжить обработку входящих пакетов.
        while (true) {
            const int rc = connect_and_process();
            if (config_.max_packets > 0 && rc == EXIT_SUCCESS) {
                return EXIT_SUCCESS;
            }
            if (config_.max_packets > 0) {
                return EXIT_FAILURE;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(config_.reconnect_ms));
        }
    }

private:
    int connect_and_process() {
        std::string error;
        Socket socket = Socket::connect_to(config_.host, config_.port, error);
        if (!socket.valid()) {
            log(LogLevel::Warning, kComponent, "connect failed: " + error);
            return EXIT_FAILURE;
        }

        const HelloMessage hello{kProtocolVersion, ClientRole::NodeB, config_.api_key};
        if (!socket.send_all(with_newline(serialize_hello(hello)), error)) {
            log(LogLevel::Warning, kComponent, "handshake send failed: " + error);
            return EXIT_FAILURE;
        }

        log(LogLevel::Info, kComponent,
            "connected to " + config_.host + ":" + std::to_string(config_.port));

        int64_t processed = 0;
        LineReader reader;
        std::string line;

        while (reader.read_line(socket, line, error)) {
            AccelPacket packet;
            if (!parse_accel(line, packet, error)) {
                log(LogLevel::Warning, kComponent, "invalid accel packet: " + error);
                continue;
            }

            // Узел B намеренно остается без состояния: результат привязан к исходной
            // метке времени и возвращается без дополнительных таблиц соответствия.
            const double module = std::sqrt(packet.x * packet.x +
                                            packet.y * packet.y +
                                            packet.z * packet.z);
            const AccelModule response{kProtocolVersion, packet.timestamp, module};
            if (!socket.send_all(with_newline(serialize_module(response)), error)) {
                log(LogLevel::Warning, kComponent, "module send failed: " + error);
                break;
            }

            ++processed;
            if (processed == 1 || processed % 50 == 0) {
                log(LogLevel::Info, kComponent,
                    "processed packets: " + std::to_string(processed));
            }

            if (config_.max_packets > 0 && processed >= config_.max_packets) {
                socket.shutdown_both();
                socket.close();
                return EXIT_SUCCESS;
            }
        }

        log(LogLevel::Warning, kComponent, "connection closed: " + error);
        return EXIT_FAILURE;
    }

    NodeBConfig config_;
};

void print_help() {
    std::cout
            << "Usage: accel_node_b [--config configs/node_b.conf] [--host 127.0.0.1] "
               "[--port 5050] [--api_key KEY] [--max_packets 0]\n";
}

NodeBConfig load_config(int argc, char** argv) {
    const CliOptions cli = CliOptions::parse(argc, argv);
    if (cli.has("help")) {
        print_help();
        std::exit(EXIT_SUCCESS);
    }

    const std::string config_path = choose_string(cli, {}, "config", "");
    const KeyValueConfig file_config =
            config_path.empty() ? KeyValueConfig{} : KeyValueConfig::load_required(config_path);

    NodeBConfig config;
    config.host = choose_string(cli, file_config, "host", config.host);
    config.port = static_cast<uint16_t>(choose_int(cli, file_config, "port", config.port));
    config.api_key = choose_string(cli, file_config, "api_key", config.api_key);
    config.reconnect_ms = choose_int(cli, file_config, "reconnect_ms", config.reconnect_ms);
    config.max_packets = choose_int64(cli, file_config, "max_packets", config.max_packets);
    return config;
}

} // namespace

int main(int argc, char** argv) {
    try {
        NodeBService service(load_config(argc, argv));
        return service.run();
    } catch (const std::exception& ex) {
        accel::log(accel::LogLevel::Error, kComponent, ex.what());
        return EXIT_FAILURE;
    }
}
