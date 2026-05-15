#include "common/config.hpp"
#include "common/logger.hpp"
#include "common/protocol.hpp"
#include "common/sensor_emulator.hpp"
#include "common/socket.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

namespace {

using namespace accel;

constexpr const char* kComponent = "node_a";

struct NodeAConfig {
    std::string host = "127.0.0.1";
    uint16_t port = 5050;
    std::string api_key = "local-demo-secret-change-me";
    double frequency_hz = 50.0;
    int reconnect_ms = 1000;
    int duplicate_every = 25;
    int64_t samples = 0;
    int linger_ms = 1500;
    std::string log_file = "accel_module.log";
};

void ensure_parent_directory(const std::string& path) {
    const std::filesystem::path target(path);
    const auto parent = target.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent);
    }
}

class NodeAService {
public:
    explicit NodeAService(NodeAConfig config)
        : config_(std::move(config)) {}

    int run() {
        ensure_parent_directory(config_.log_file);
        std::ofstream module_log(config_.log_file, std::ios::app);
        if (!module_log.is_open()) {
            log(LogLevel::Error, kComponent, "cannot open log file: " + config_.log_file);
            return EXIT_FAILURE;
        }

        // В бесконечном режиме сервис живет как демон: при обрыве соединения
        // выдерживает паузу и пробует подключиться заново.
        while (true) {
            if (connect_and_stream(module_log) == EXIT_SUCCESS && config_.samples > 0) {
                return EXIT_SUCCESS;
            }

            if (config_.samples > 0) {
                return EXIT_FAILURE;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(config_.reconnect_ms));
        }
    }

private:
    int connect_and_stream(std::ofstream& module_log) {
        std::string error;
        Socket socket = Socket::connect_to(config_.host, config_.port, error);
        if (!socket.valid()) {
            log(LogLevel::Warning, kComponent, "connect failed: " + error);
            return EXIT_FAILURE;
        }

        const HelloMessage hello{kProtocolVersion, ClientRole::NodeA, config_.api_key};
        if (!socket.send_all(with_newline(serialize_hello(hello)), error)) {
            log(LogLevel::Warning, kComponent, "handshake send failed: " + error);
            return EXIT_FAILURE;
        }

        log(LogLevel::Info, kComponent,
            "connected to " + config_.host + ":" + std::to_string(config_.port));

        std::atomic<bool> stop{false};
        // Отправка сэмплов и прием результатов разделены: Node A может писать
        // поток 50 Гц и одновременно сохранять ответы от сервера.
        std::thread sender([this, &socket, &stop] {
            sensor_loop(socket, stop);
        });

        LineReader reader;
        std::string line;
        while (!stop.load() && reader.read_line(socket, line, error)) {
            AccelModule module;
            if (!parse_module(line, module, error)) {
                log(LogLevel::Warning, kComponent, "invalid module packet: " + error);
                continue;
            }

            module_log << module.timestamp << ',' << module.module << '\n';
            module_log.flush();
            log(LogLevel::Debug, kComponent,
                "module saved: timestamp=" + std::to_string(module.timestamp) +
                        ", module=" + std::to_string(module.module));
        }

        stop.store(true);
        socket.shutdown_both();
        socket.close();
        if (sender.joinable()) {
            sender.join();
        }

        log(LogLevel::Warning, kComponent, "connection closed: " + error);
        return config_.samples > 0 ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    void sensor_loop(Socket& socket, std::atomic<bool>& stop) {
        SensorEmulator emulator(config_.frequency_hz, config_.duplicate_every);
        const auto period = std::chrono::microseconds(
                static_cast<int64_t>(1000000.0 / config_.frequency_hz));

        int64_t sent = 0;
        auto next_tick = std::chrono::steady_clock::now();

        while (!stop.load() && (config_.samples <= 0 || sent < config_.samples)) {
            AccelPacket packet = emulator.next_packet();
            std::string error;
            if (!socket.send_all(with_newline(serialize_accel(packet)), error)) {
                log(LogLevel::Warning, kComponent, "packet send failed: " + error);
                break;
            }

            ++sent;
            if (sent == 1 || sent % static_cast<int64_t>(config_.frequency_hz) == 0) {
                log(LogLevel::Info, kComponent, "sent samples: " + std::to_string(sent));
            }

            next_tick += period;
            // steady_clock защищает частоту отправки от изменений системного времени.
            std::this_thread::sleep_until(next_tick);
        }

        if (config_.samples > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(config_.linger_ms));
            stop.store(true);
            socket.shutdown_both();
        }
    }

    NodeAConfig config_;
};

void print_help() {
    std::cout
            << "Usage: accel_node_a [--config configs/node_a.conf] [--host 127.0.0.1] "
               "[--port 5050] [--api_key KEY] [--frequency_hz 50] "
               "[--log_file accel_module.log] [--samples 0]\n";
}

NodeAConfig load_config(int argc, char** argv) {
    const CliOptions cli = CliOptions::parse(argc, argv);
    if (cli.has("help")) {
        print_help();
        std::exit(EXIT_SUCCESS);
    }

    const std::string config_path = choose_string(cli, {}, "config", "");
    const KeyValueConfig file_config =
            config_path.empty() ? KeyValueConfig{} : KeyValueConfig::load_required(config_path);

    NodeAConfig config;
    config.host = choose_string(cli, file_config, "host", config.host);
    config.port = static_cast<uint16_t>(choose_int(cli, file_config, "port", config.port));
    config.api_key = choose_string(cli, file_config, "api_key", config.api_key);
    config.frequency_hz = choose_double(cli, file_config, "frequency_hz", config.frequency_hz);
    config.reconnect_ms = choose_int(cli, file_config, "reconnect_ms", config.reconnect_ms);
    config.duplicate_every = choose_int(cli, file_config, "duplicate_every", config.duplicate_every);
    config.samples = choose_int64(cli, file_config, "samples", config.samples);
    config.linger_ms = choose_int(cli, file_config, "linger_ms", config.linger_ms);
    config.log_file = choose_string(cli, file_config, "log_file", config.log_file);
    return config;
}

} // namespace

int main(int argc, char** argv) {
    try {
        NodeAService service(load_config(argc, argv));
        return service.run();
    } catch (const std::exception& ex) {
        accel::log(accel::LogLevel::Error, kComponent, ex.what());
        return EXIT_FAILURE;
    }
}
